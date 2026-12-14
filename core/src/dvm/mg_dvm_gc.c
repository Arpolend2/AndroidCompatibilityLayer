/*
 * The collector: a non-moving mark and sweep that stops the world (docs/JAVA.md, "The collector"). It stops every other
 * thread of the runtime's where it is, follows references from the roots, lets the threads go on, and frees what it did
 * not reach (mg_dvm_gc); or only counts it (mg_dvm_gc_census). It runs on the allocating thread when enough has been made
 * since the last collection (the larger of 8 MB and half of what lived after it, native memory registered counted in), on
 * System.gc(), and before an allocation fails.
 *
 * Roots, and how each is read:
 *  - exactly: every linked class's static fields of reference type, its Class object and the error its initialisation
 *    threw; the interned strings (each DEX file's resolved string constants among them); each thread's pending exception, its
 *    java.lang.Thread and its scratch value; the proxies' method arrays; the JNI layer's global (and weak global)
 *    references, reflected methods and stand-in statics (mg_jni_gc_roots); the runtime's preallocated OutOfMemoryError and
 *    the app's class loader; and what C code registered (mg_dvm_add_root);
 *  - conservatively: every thread's frame stack (the interpreter's registers are untyped) and every thread's C stack from
 *    where it was stopped to its base, with the registers it was stopped with. A word that points into an object keeps it.
 * Inside objects it is exact: a class's reference slots (made at its first instance, mg_dvm_gc_class_ready), all of an
 * object array, nothing of a string or a primitive array, and the JNI layer's by-name fields marked as objects.
 *
 * Between the stop and the resume nothing is allocated, freed or logged: a stopped thread may hold the C library's heap lock
 * or the log's. The mark stack is the collector's own, kept from one collection to the next and grown before a stop to as
 * many entries as the heap has objects, where that can be had ("the collector's own memory"); should it run out all the
 * same, the overflow is finished by going over the heap for marked objects instead of allocating. The mark is shared with
 * helper threads of the collector's own once there is enough of it ("marking in parallel").
 */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

#include "mg_dvm_internal.h"
#include "../mg_core.h"

/* ------------------------------------------------------------ the C roots */

/* (A Java app's GL threads take 32, the window's layers 8, native code's windows of SurfaceViews 48: 64 was not enough.) */
#define MAX_ROOTS 256
static mg_jobj **g_roots[MAX_ROOTS];
static volatile i32 g_nroots;

void mg_dvm_add_root(mg_jobj **slot)
{
    i32 i, n = g_nroots;
    for (i = 0; i < n; i++)
        if (g_roots[i] == slot) return;
    i = mg_atomic_add(&g_nroots, 1) - 1;
    if (i < MAX_ROOTS) g_roots[i] = slot;
    else mg_err("dvm: more than %d roots registered in C; %p is not one", MAX_ROOTS, (void *)slot);
}

/* --------------------------------------------------------- the class's slots */

void mg_dvm_gc_class_ready(mg_dvm_class *c)
{
    mg_dvm_class *k;
    u32 n = 0, *slots;
    int i;
    if (c->ref_slots_ready) return;
    for (k = c; k; k = k->super)
        for (i = 0; i < k->nifields; i++)
            if ((k->ifields[i].type[0] == 'L' || k->ifields[i].type[0] == '[') && k->ifields[i].slot < 0xFFFFFFF0u) n++;
    slots = n ? (u32 *)mg_alloc(sizeof(u32) * n) : NULL;
    n = 0;
    for (k = c; k; k = k->super)
        for (i = 0; i < k->nifields; i++)
            if ((k->ifields[i].type[0] == 'L' || k->ifields[i].type[0] == '[') && k->ifields[i].slot < 0xFFFFFFF0u) slots[n++] = k->ifields[i].slot;
    mg_dvm_lock();
    if (!c->ref_slots_ready) {
        mg_dvm_method *fin = mg_dvm_find_virtual(c, mg_dvm_intern("finalize"), mg_dvm_intern("()V"));
        c->ref_slots = slots;
        c->nref_slots = n;
        /* A java.lang.ref class: which kind, by the nearest of the three it descends from. */
        for (k = c; k && !c->gc_ref; k = k->super) {
            if (!strcmp(k->name, "java/lang/ref/SoftReference")) c->gc_ref = 1;
            else if (!strcmp(k->name, "java/lang/ref/WeakReference")) c->gc_ref = 2;
            else if (!strcmp(k->name, "java/lang/ref/PhantomReference")) c->gc_ref = 3;
        }
        /* Finalizable, as ART has it: a finalize() other than Object's, and not one that only returns. */
        c->finalizable = fin && fin->cls != g_dvm.c_object && fin->insns && fin->ninsns > 1;
        mg_atomic_xchg(&c->ref_slots_ready, 1);
        slots = NULL;
    }
    mg_dvm_unlock();
    free(slots);
}

/* --------------------------------------------- references and finalizers */

/*
 * java.lang.ref.Reference's own slots, found once: its referent is not followed while marking, and pendingNext links what
 * the reference thread hands to ReferenceQueue.enqueuePending. -1: not there (the built-in java.lang has no references).
 */
static i32 g_referent = -1, g_pending_next = -1, g_queue = -1;
static volatile i32 g_ref_slots_known;

static void ref_slots_known(void)
{
    mg_dvm_class *r;
    mg_dvm_field *f;
    if (g_ref_slots_known) return;
    r = mg_dvm_class_exists("java/lang/ref/Reference") ? mg_dvm_find_class("java/lang/ref/Reference") : NULL;
    if (!r) mg_dvm_clear_pending();
    if (r && (f = mg_dvm_find_field(r, "referent", false)) != NULL) g_referent = (i32)f->slot;
    if (r && (f = mg_dvm_find_field(r, "pendingNext", false)) != NULL) g_pending_next = (i32)f->slot;
    if (r && (f = mg_dvm_find_field(r, "queue", false)) != NULL) g_queue = (i32)f->slot;
    mg_atomic_xchg(&g_ref_slots_known, 1);
}

/* Objects to finalize: those made (`g_finalizable`, not roots), and those found unreachable, waiting for their finalize() (roots). */
static mg_lock g_final_lock = MG_LOCK_INIT;
static mg_cond g_final_cond = MG_COND_INIT;
static mg_jobj **g_finalizable, **g_to_finalize;
static u32 g_nfinalizable, g_cap_finalizable, g_nto_finalize, g_cap_to_finalize;
static volatile i32 g_finalizing;      /* finalize() calls under way on the reference thread */
/*
 * Reference objects in the heap: made, less those the sweep freed (mg_dvm_gc_reference_gone) -- what the list of those
 * found while marking may need. It counted every one ever made, and the list was allocated that long at each collection.
 */
static volatile i32 g_references;
/* What the last collections cleared and the reference thread is to hand to ReferenceQueue.enqueuePending: circular, through pendingNext. */
static mg_jobj *g_pending_refs;
static mg_thread *g_ref_thread;

void mg_dvm_gc_reference_gone(void) { mg_atomic_add(&g_references, -1); }

static u32 references_now(void)
{
    i32 n = g_references;
    return n > 0 ? (u32)n : 0;
}

void mg_dvm_gc_born(mg_jobj *o)
{
    mg_dvm_class *c = mg_dvm_class_of(o);
    if (c->gc_ref) {
        ref_slots_known();
        mg_atomic_add(&g_references, 1);
    }
    if (!c->finalizable) return;
    mg_lock_acquire(&g_final_lock);
    if (g_nfinalizable == g_cap_finalizable) {
        u32 cap = g_cap_finalizable ? g_cap_finalizable * 2 : 256;
        mg_jobj **grown = (mg_jobj **)realloc(g_finalizable, sizeof(*grown) * cap);
        if (grown) {
            g_finalizable = grown;
            g_cap_finalizable = cap;
        }
    }
    if (g_nfinalizable < g_cap_finalizable) g_finalizable[g_nfinalizable++] = o;
    mg_lock_release(&g_final_lock);
}

/* ---------------------------------------------------------------- marking */

/* One thread's marking: its stack of objects whose references are still to be followed, and what it marked. */
typedef struct gc_work_time {
    u64 wall_ns, cpu_ns;
    u32 segments;
    bool cpu_available;
} gc_work_time;

typedef struct gc_work_clock {
    u64 wall, cpu;
} gc_work_clock;

static gc_work_clock gc_work_now(void)
{
    gc_work_clock clock;
    clock.wall = mg_time_monotonic_ns();
    clock.cpu = mg_thread_cpu_ns(NULL);
    return clock;
}

static void gc_work_add(gc_work_time *time, gc_work_clock start)
{
    gc_work_clock end = gc_work_now();
    time->segments++;
    if (end.wall >= start.wall) time->wall_ns += end.wall - start.wall;
    if (!start.cpu || end.cpu < start.cpu) time->cpu_available = false;
    else time->cpu_ns += end.cpu - start.cpu;
}

typedef struct marker {
    void **stack;
    u32 n, cap;
    u64 marked, marked_bytes, conservative, conservative_bytes;   /* objects marked; their bytes; marked first by a conservative root */
    bool counting_conservative;
    u32 classes, strings;              /* exact roots read: classes, interned strings */
    gc_work_time root_work, graph_work;
} marker;

typedef struct gc_state {
    marker main;                       /* the collecting thread's, its stack with room for every object there is (mark_room) */
    u32 peak;                          /* the most its stack held at once (the pool's, while the mark is shared) */
    u32 rescans;                       /* walks of the heap for marked objects its overflows took (heap_rescan_marked) */
    bool overflow;
    mg_jobj **found;                   /* reference objects whose referent was not followed, to decide about after marking */
    volatile i32 nfound;
    u32 cap_found;
    bool soft_kept;                    /* soft references kept: each one's referent followed while marking, as a strong one's */
    u32 cleared, enqueued, finalizable;
    u32 markers;                       /* threads that marked at once, at the most */
    u64 roots_ns, stacks_ns;           /* the mark's time on the exact roots and on the conservative scan, the rest following */
    u64 classes_ns, strings_ns, jni_ns;
    u32 classes, strings, jni_roots;
    bool roots_shared;                 /* the classes and the interned strings read by all the threads (classes_ns their time with what they hold) */
    gc_work_time root_work, graph_work;
} gc_state;

static gc_state G;
static bool g_breakdown_active;
static MG_THREAD_LOCAL bool t_main;

/*
 * The collector's own memory, had once and kept from one collection to the next: the mark stack (the pool while the mark
 * is shared) and the list of reference objects found while marking, each grown before a stop to what the heap needs, where
 * that can be had, and never given back. Each was allocated at every collection, as long as the heap had objects, and freed
 * after: WhatsApp's 1.5 million objects wanted 6 MB in one piece while its process had no stretch of addresses so long, and
 * every collection from then on was given up -- "not collected (... no memory for the mark stack)", dozens a second --
 * until an OutOfMemoryError (HP Elite x3, 0.1.0.671). Where one cannot grow, it stays as it was: the mark stack overflows
 * into a walk of the heap for marked objects (heap_rescan_marked), a reference with no room on the list keeps its referent
 * this time; and before the first growth there are small ones of the collector's own, so that it always has some.
 */
#define MARK_FIRST 16384u
#define FOUND_FIRST 1024u
static void *g_mark_first[MARK_FIRST];
static void **g_mark = g_mark_first;
static u32 g_mark_cap = MARK_FIRST;
static void *g_found_first[FOUND_FIRST];
static void **g_found = g_found_first;
static u32 g_found_cap = FOUND_FIRST;

/* `*buf` (of `*cap` pointers, `first` the collector's own) grown to `want` and half again, or to `want`; as it was when neither can be had. */
static void room_for(void ***buf, u32 *cap, void **first, u32 want)
{
    void **grown;
    u32 n;
    if (*cap >= want) return;
    n = want + want / 2;
    grown = (void **)malloc(sizeof(void *) * (size_t)n);
    if (!grown) {
        n = want;
        grown = (void **)malloc(sizeof(void *) * (size_t)n);
    }
    if (!grown) return;
    if (*buf != first) free(*buf);
    *buf = grown;
    *cap = n;
}

/* Before a stop: a mark stack with an entry for each of the heap's `objects` (it then cannot overflow), and a list with room for `refs` references. */
static void marking_room(u32 objects, u32 refs)
{
    room_for(&g_mark, &g_mark_cap, g_mark_first, objects + 64);
    room_for(&g_found, &g_found_cap, g_found_first, refs + 1024);
}

static volatile bool g_parallel;       /* the mark shared with the helpers right now: marks set with an interlocked exchange */
/*
 * Marking alongside the app (collect_alongside): marks set with an interlocked exchange (the app's threads make objects
 * marked meanwhile, in the same words), and the JNI layer's by-name fields of an object left for the second stop, where
 * every object that has them is followed again (they are C memory the layer may move as it adds one).
 */
static volatile bool g_alongside;
/* On hosts without page write-watch, mutators record changed objects for the second stop. */
static volatile i32 g_barrier_active;
/*
 * The machine near the end of its memory: Play Store's heap on a Lumia 650 grew from 133 to 270 MB while a marking that
 * gave way to the app took 8.7 s, until Windows ended it with the phone's 927 MB gone. Then the markers keep their usual
 * priority, and one that makes a budget's worth while the marking goes on waits for it (budget_after keeps the budget
 * within what is free).
 *
 * Not the app's limit, which Windows 10 Mobile does not hold a foreground app to: TikTok Lite ran at 500 MB of a
 * "limit" of 390, and judged by three fifths of it, every collection was pressed and the budget the least, 8 MB: one
 * collection each 0.8 s, which freed 7 MB each of a heap that lived at 175 (package 619).
 */
static volatile bool g_pressed;
#define PRESSED_BELOW (160ull << 20) /* the machine's free memory under which the collector is pressed */
#define KEEP_FREE (96ull << 20)      /* what a budget leaves the machine at least */
/*
 * A collection alongside the app is behind: an allocating thread has made half a budget more than the one that asked for
 * it, or waits for it (mg_dvm_gc). Its markers then keep their usual priority until it ends, and the next one starts so
 * when this one was (g_hurry_asked, collect_alongside): WhatsApp's collections marked at the lowest priority for 4 to 16 s
 * while its threads, Google Play services' among them, made 100 to 300 MB meanwhile, and its heap grew to 565 MB of
 * blocks for some 95 MB that lived (HP Elite x3, 0.1.0.671).
 */
static volatile i32 g_hurry, g_hurry_asked;

/* Whether the machine has less than PRESSED_BELOW free; where the host does not say, whether the app uses more than three
   fifths of its limit (a test's probes); false where neither is known. */
static bool memory_pressed(void)
{
    const u64 available = mg_mem_available();
    if (available) return available < PRESSED_BELOW;
    {
        const u64 limit = mg_mem_limit(), used = mg_mem_usage();
        return limit && used > limit / 5 * 3;
    }
}

static void spill(marker *k);

/*
 * Whether the bytes marked are counted: by a collection that stops the app, whose budget is half of what it marked, and
 * by a census. One alongside the app does not count them (the heap says what lives), and so reads nothing of an object
 * it only pushes at a stop: each was a read of its own of memory nothing else was reading -- the classes' Class objects
 * and the interned strings among them, Spotify's 45,000 and 60,000 -- on a Lumia 650 whose memory was half compressed.
 */
static bool g_counting = true;

/* An object reached: marked, and its references to follow later. `o` is an object's start, or anything else (ignored: nothing is read of it before the heap has said it is an object). */
static void reach(marker *k, void *o)
{
    if (!o || !(g_parallel || g_alongside ? mg_dvm_heap_set_mark_shared(o) : mg_dvm_heap_set_mark(o))) return;
    k->marked++;
    if (k->counting_conservative) k->conservative++;
    if (g_counting) {
        k->marked_bytes += MG_DVM_OBJ(o)->size;
        if (k->counting_conservative) k->conservative_bytes += MG_DVM_OBJ(o)->size;
    }
    if (k->n == k->cap && k != &G.main) spill(k);
    if (k->n < k->cap) {
        k->stack[k->n++] = o;
        if (k == &G.main && k->n > G.peak) G.peak = k->n;
    } else {
        G.overflow = true;
    }
}

/* A precise reference: an object of the runtime's, when the heap has it (one from before it started, or a C object, is not). */
static void reach_ref(mg_jobj *o, void *user)
{
    (void)user;
    reach(&G.main, o);
}

/* A word that may point into an object. */
static void reach_word(marker *k, mg_addr w) { reach(k, mg_dvm_heap_find(w)); }

/* A reference object whose referent is decided about after marking, kept in the list; false when it has no room left. */
static bool found_add(mg_jobj *r)
{
    i32 at = mg_atomic_add(&G.nfound, 1) - 1;
    if ((u32)at < G.cap_found) {
        G.found[at] = r;
        return true;
    }
    mg_atomic_add(&G.nfound, -1);
    return false;
}

static void scan_words(marker *k, mg_addr from, mg_addr to)
{
    mg_addr p;
    from = MG_ALIGN_UP(from, sizeof(mg_addr));
    for (p = from; p + sizeof(mg_addr) <= to; p += sizeof(mg_addr)) reach_word(k, *(const mg_addr *)p);
}

static void follow(marker *k, void *p)
{
    mg_dvm_obj *o = (mg_dvm_obj *)p;
    mg_jobj *j = &o->j;
    u32 i;
    if (j->kind == MG_J_OBJ_ARRAY) {
        /* (An array a stopped thread is making may have its length and not yet its elements: mg_dvm_alloc_array.) */
        if (j->u.oarr.v)
            for (i = 0; i < j->u.oarr.len; i++) reach(k, j->u.oarr.v[i]);
    } else if (j->kind != MG_J_PRIM_ARRAY && j->kind != MG_J_STRING && o->cls && o->cls->ref_slots_ready) {
        mg_jvalue *slots = mg_dvm_slots(j);
        bool reference = o->cls->gc_ref && g_referent >= 0 && g_pending_next >= 0;
        for (i = 0; i < o->cls->nref_slots; i++) {
            /* A reference's referent is not followed: it is decided about after marking (process_references). */
            if (reference && o->cls->ref_slots[i] == (u32)g_referent) continue;
            reach(k, slots[o->cls->ref_slots[i]].l);
        }
        if (reference && slots[g_referent].l) {
            /*
             * A soft one, when soft ones are kept, is followed as it is (alongside the app, not at the second stop, and the
             * soft ones its referent reaches with it); one already waiting to be enqueued (pendingNext set) keeps its
             * referent as it is; so does one the list has no room for.
             */
            if ((o->cls->gc_ref == 1 && G.soft_kept) || slots[g_pending_next].l || !found_add(j)) reach(k, slots[g_referent].l);
        }
    }
    if (j->fields && !g_alongside)
        for (i = 0; i < (u32)j->nfields; i++)
            if (j->fields[i].is_object) reach(k, j->fields[i].v.l);
}

/* The runtime's objects given fields by name (mg_jni.c): their fields followed again at the second stop of marking alongside. */
static mg_lock g_fields_lock = MG_LOCK_INIT;
static mg_jobj **g_with_fields;
static u32 g_nwith_fields, g_cap_with_fields;

void mg_dvm_gc_has_fields(mg_jobj *o)
{
    u32 i;
    mg_lock_acquire(&g_fields_lock);
    for (i = 0; i < g_nwith_fields && g_with_fields[i] != o; i++) {}
    if (i == g_nwith_fields) {
        if (g_nwith_fields == g_cap_with_fields) {
            u32 cap = g_cap_with_fields ? g_cap_with_fields * 2 : 64;
            mg_jobj **grown = (mg_jobj **)realloc(g_with_fields, sizeof(*grown) * cap);
            if (grown) {
                g_with_fields = grown;
                g_cap_with_fields = cap;
            }
        }
        if (g_nwith_fields < g_cap_with_fields) g_with_fields[g_nwith_fields++] = o;
    }
    mg_lock_release(&g_fields_lock);
}

void mg_dvm_gc_fields_gone(mg_jobj *o)
{
    u32 i;
    mg_lock_acquire(&g_fields_lock);
    for (i = 0; i < g_nwith_fields; i++)
        if (g_with_fields[i] == o) {
            g_with_fields[i] = g_with_fields[--g_nwith_fields];
            break;
        }
    mg_lock_release(&g_fields_lock);
}

static void follow_main(void *p) { follow(&G.main, p); }
static void follow_by(void *p, void *k) { follow((marker *)k, p); }

/* ------------------------------------------------------ marking in parallel */

/*
 * The mark is shared with helper threads of the collector's own -- one fewer than the processors, three at the most --
 * once the collecting thread's stack holds enough to share: that stack becomes a pool, each thread takes a chunk of it at a
 * time into a stack of its own and follows references from there, gives half of its stack back when another thread has
 * nothing left (or its own is full), and the mark is done when every thread has nothing and the pool is empty. A mark is
 * set with an interlocked compare-and-swap meanwhile, so that each object is pushed by one thread. The helpers are not the
 * runtime's threads (nothing stops them), and neither allocate nor log: their stacks are made with them, before the first
 * collection. Yandex Maps' collections marked 770,000 objects in 325 ms on one thread, every five seconds. The flag
 * no-parallel-gc keeps it on the one.
 */
#define MAX_HELPERS (MG_DVM_GC_WORKERS - 1)
#define HELPER_STACK 16384u            /* entries in a marking thread's own stack */
#define PARALLEL_MIN 2048u             /* objects waiting before the mark is shared */
#define CHUNK 256u

static marker g_markers[MAX_HELPERS + 1];    /* [0]: the collecting thread's own while the mark is shared */
static int g_nhelpers;
static bool g_helpers_tried;
static mg_lock g_mark_lock = MG_LOCK_INIT;
static mg_cond g_mark_start = MG_COND_INIT, g_mark_work = MG_COND_INIT, g_mark_end = MG_COND_INIT;
static void **g_pool;                  /* the collecting thread's stack while shared; under g_mark_lock */
static volatile u32 g_npool;
static u32 g_pool_cap, g_generation, g_finished;
static int g_working, g_idle;          /* threads marking this time; of them, those with nothing to do */
static void (*g_round_fn)(void *arg, int worker);   /* what the helpers do this round (run_round) */
static void *g_round_arg;
static volatile i32 g_any_idle;
static bool g_done;

/*
 * The priority a marking thread takes for a round: while the app goes on beside it (marking alongside), the lowest, below
 * the app's own threads, which give way to the shell's (mg_app_threads_give_way) -- four markers had the four cores of an
 * HP Elite x3 for up to a second at each of TikTok Lite's collections, every ten seconds, and its frames stopped; with the
 * world stopped, or the collection behind (g_hurry), the usual one, so that it ends soon. Looked at again as it marks
 * (marker_priority_now). `t_marker_level` the thread's own, as last set (0 where nothing set it: an app's thread that
 * collects with the world stopped is left as it is).
 */
static MG_THREAD_LOCAL int t_marker_level;
/*
 * The collector's threads (its helpers and the thread of collections alongside the app), whose priority hurry() raises from
 * outside: a thread of the lowest priority that the app's threads keep from running would not get to raising its own. And
 * how many times it has, which a marker's next look at its priority goes by (its own level then no longer says it).
 */
static mg_thread *g_marker_threads[MG_DVM_GC_WORKERS + 1];
static volatile i32 g_nmarker_threads, g_raised;
static MG_THREAD_LOCAL i32 t_marker_raised;

static void marker_priority(void)
{
    const int want = g_alongside && !g_pressed && !g_hurry ? -2 : 0;
    if (t_marker_level == want && t_marker_raised == g_raised) return;
    t_marker_level = want;
    t_marker_raised = g_raised;
    mg_thread_set_priority(NULL, want);
}

static void marker_thread_known(mg_thread *t)
{
    i32 n = g_nmarker_threads;
    if (n >= (i32)MG_COUNT(g_marker_threads)) return;
    g_marker_threads[n] = t;
    mg_atomic_xchg(&g_nmarker_threads, n + 1);
}

/*
 * For the tests: what a marker at the lowest priority gets of a phone whose cores the app's threads keep busy -- `pace`
 * objects followed, then a millisecond asleep, while it marks alongside the app at that priority (0: as the host's
 * scheduler has it). Under qemu and on the PC every marker has a core of its own, and the lowest priority costs it nothing.
 */
static volatile u32 g_marker_pace;

void mg_dvm_gc_set_marker_pace(u32 pace) { g_marker_pace = pace; }

/*
 * After each object a marking thread follows: every 4096, a collection found behind meanwhile has its markers' priority
 * raised; and the tests' pace (g_marker_pace) kept while the priority is the lowest.
 */
#define marker_priority_now(count)                                                                                              \
    do {                                                                                                                         \
        ++(count);                                                                                                               \
        if (!((count) & 4095) && t_marker_level < 0 && g_hurry) marker_priority();                                               \
        if (g_marker_pace && t_marker_level < 0 && !g_hurry && !((count) % g_marker_pace)) mg_sleep_ns(1000000ull);              \
    } while (0)

/* Half of a marking thread's stack to the pool, for the others (its own full, or another one idle). */
static void spill(marker *k)
{
    u32 half = k->n / 2;
    mg_lock_acquire(&g_mark_lock);
    if (g_npool + half > g_pool_cap) half = g_pool_cap - g_npool;
    memcpy(g_pool + g_npool, k->stack + k->n - half, sizeof(void *) * half);
    g_npool += half;
    if (g_npool > G.peak) G.peak = g_npool;
    k->n -= half;
    if (g_idle) mg_cond_broadcast(&g_mark_work);
    mg_lock_release(&g_mark_lock);
}

/* A thread's share of the mark: until every thread has nothing left and the pool is empty. */
static void mark_shared(marker *k)
{
    u32 followed = 0;
    for (;;) {
        while (k->n) {
            void *o = k->stack[--k->n];
            follow(k, o);
            if (g_any_idle && !g_npool && k->n > 64) spill(k);
            marker_priority_now(followed);
        }
        mg_lock_acquire(&g_mark_lock);
        for (;;) {
            if (g_npool) {
                u32 take = g_npool < CHUNK ? g_npool : CHUNK;
                g_npool -= take;
                memcpy(k->stack, g_pool + g_npool, sizeof(void *) * take);
                k->n = take;
                break;
            }
            if (g_done) break;
            g_idle++;
            mg_atomic_xchg(&g_any_idle, 1);
            if (g_idle == g_working) {
                g_done = true;
                mg_cond_broadcast(&g_mark_work);
                break;
            }
            mg_cond_wait(&g_mark_work, &g_mark_lock);
            g_idle--;
            if (!g_idle) mg_atomic_xchg(&g_any_idle, 0);
        }
        mg_lock_release(&g_mark_lock);
        if (!k->n) return;
    }
}

static MG_HOSTCB void helper_main(void *arg)
{
    int worker = (int)((marker *)arg - g_markers);
    /*
     * From the first round: the helpers are made before any (helpers_start), and one that starts running late must still
     * take its part in it, which the others wait for.
     */
    u32 seen = 0;
    for (;;) {
        mg_lock_acquire(&g_mark_lock);
        while (g_generation == seen) mg_cond_wait(&g_mark_start, &g_mark_lock);
        seen = g_generation;
        mg_lock_release(&g_mark_lock);
        marker_priority();
        g_round_fn(g_round_arg, worker);
        mg_lock_acquire(&g_mark_lock);
        g_finished++;
        mg_cond_signal(&g_mark_end);
        mg_lock_release(&g_mark_lock);
    }
}

/* The helpers, once, before any collection stops anything (they are made with their stacks). */
static void helpers_start(void)
{
    int want, i;
    if (g_helpers_tried) return;
    g_helpers_tried = true;
    want = mg_cpu_count() - 1;
    if (want > MAX_HELPERS) want = MAX_HELPERS;
    if (want < 1 || mg_flag("no-parallel-gc")) return;
    for (i = 0; i <= want; i++) {
        g_markers[i].stack = (void **)malloc(sizeof(void *) * HELPER_STACK);
        if (!g_markers[i].stack) break;
        g_markers[i].cap = HELPER_STACK;
        if (i) {
            mg_thread *th = mg_thread_start(helper_main, &g_markers[i], (size_t)64 << 10, "gc marker");
            if (!th) break;
            marker_thread_known(th);
            mg_thread_detach(th);
            g_nhelpers = i;
        }
    }
}

/* `fn` run by the collecting thread (worker 0) and every helper at once, until each has returned. */
static void run_round(void (*fn)(void *arg, int worker), void *arg)
{
    mg_lock_acquire(&g_mark_lock);
    g_round_fn = fn;
    g_round_arg = arg;
    g_finished = 0;
    g_generation++;
    mg_cond_broadcast(&g_mark_start);
    mg_lock_release(&g_mark_lock);
    fn(arg, 0);
    mg_lock_acquire(&g_mark_lock);
    while (g_finished < (u32)g_nhelpers) mg_cond_wait(&g_mark_end, &g_mark_lock);
    mg_lock_release(&g_mark_lock);
}

int mg_dvm_gc_share(void (*fn)(void *arg, int worker), void *arg)
{
    if (!g_nhelpers) {
        fn(arg, 0);
        return 1;
    }
    run_round(fn, arg);
    return g_nhelpers + 1;
}

static void mark_round(void *arg, int worker)
{
    gc_work_clock start;
    (void)arg;
    if (g_breakdown_active) start = gc_work_now();
    mark_shared(&g_markers[worker]);
    if (g_breakdown_active) gc_work_add(&g_markers[worker].graph_work, start);
}

/*
 * The exact roots of the classes and the interned strings, shared: the class table's buckets and the interned strings'
 * slots in parts, each thread taking the next part and marking into its own stack, then the mark going on shared
 * (mark_shared). On the one thread they were Yandex Maps' 55,000 classes in 23 ms and 42,000 strings in 12, of a 140 ms
 * mark (package 528).
 */
#define ROOT_BUCKETS 1024u
#define ROOT_SLOTS 2048u
static volatile i32 g_root_next;
static u32 g_root_class_parts, g_root_string_parts;

static void class_roots(mg_dvm_class *c, void *user);
static void string_root(mg_jobj *s, void *user);

/* The round pushes the roots and follows nothing (class_roots_pushed): each thread's stack goes to the pool. */
static bool g_roots_only;
/*
 * The round runs alongside the app (classes_alongside): each part read under the runtime's lock, which guards both tables,
 * and the parts smaller, so that an app's thread waits for the lock no more than a part's time.
 */
static bool g_roots_locked;
static u32 g_root_buckets = ROOT_BUCKETS, g_root_slots = ROOT_SLOTS;

/* What a thread pushed, nothing followed, to the pool (the rounds that push roots alone). */
static void pool_put(marker *k)
{
    mg_lock_acquire(&g_mark_lock);
    if (g_npool + k->n <= g_pool_cap) {
        memcpy(g_pool + g_npool, k->stack, sizeof(void *) * k->n);
        g_npool += k->n;
        if (g_npool > G.peak) G.peak = g_npool;
    } else {
        G.overflow = true;
    }
    k->n = 0;
    mg_lock_release(&g_mark_lock);
}

static void roots_round(void *arg, int worker)
{
    marker *k = &g_markers[worker];
    gc_work_clock start;
    (void)arg;
    if (g_breakdown_active) start = gc_work_now();
    for (;;) {
        u32 p = (u32)(mg_atomic_add(&g_root_next, 1) - 1);
        if (p >= g_root_class_parts + g_root_string_parts) break;
        if (g_roots_locked) mg_dvm_lock();
        if (p < g_root_class_parts) {
            mg_dvm_each_linked_part(p * g_root_buckets, (p + 1) * g_root_buckets, class_roots, k);
        } else {
            p -= g_root_class_parts;
            mg_dvm_interned_part(p * g_root_slots, (p + 1) * g_root_slots, string_root, k);
        }
        if (g_roots_locked) mg_dvm_unlock();
    }
    if (g_breakdown_active) gc_work_add(&k->root_work, start);
    if (g_roots_only) {
        pool_put(k);
        return;
    }
    if (g_breakdown_active) start = gc_work_now();
    mark_shared(k);
    if (g_breakdown_active) gc_work_add(&k->graph_work, start);
}

static void gc_work_merge(gc_work_time *to, const gc_work_time *from)
{
    to->wall_ns += from->wall_ns;
    to->cpu_ns += from->cpu_ns;
    to->segments += from->segments;
    if (from->segments && !from->cpu_available) to->cpu_available = false;
}

/* A round (mark_round, roots_round) by the collecting thread and the helpers, the collecting thread's stack their pool. */
static void shared(void (*round)(void *arg, int worker))
{
    int i;
    g_pool = G.main.stack;
    g_npool = G.main.n;
    g_pool_cap = G.main.cap;
    G.main.n = 0;
    for (i = 0; i <= g_nhelpers; i++) {
        marker *k = &g_markers[i];
        k->n = 0;
        k->marked = k->marked_bytes = k->conservative = k->conservative_bytes = 0;
        k->classes = k->strings = 0;
        k->counting_conservative = G.main.counting_conservative;
        if (g_breakdown_active) {
            memset(&k->root_work, 0, sizeof(k->root_work));
            memset(&k->graph_work, 0, sizeof(k->graph_work));
            k->root_work.cpu_available = k->graph_work.cpu_available = true;
        }
    }
    g_parallel = true;
    mg_lock_acquire(&g_mark_lock);
    g_working = g_nhelpers + 1;
    g_idle = 0;
    g_any_idle = 0;
    g_done = false;
    mg_lock_release(&g_mark_lock);
    run_round(round, NULL);
    g_parallel = false;
    for (i = 0; i <= g_nhelpers; i++) {
        marker *k = &g_markers[i];
        G.main.marked += k->marked;
        G.main.marked_bytes += k->marked_bytes;
        G.main.conservative += k->conservative;
        G.main.conservative_bytes += k->conservative_bytes;
        G.main.classes += k->classes;
        G.main.strings += k->strings;
        if (g_breakdown_active) {
            gc_work_merge(&G.root_work, &k->root_work);
            gc_work_merge(&G.graph_work, &k->graph_work);
        }
    }
    G.markers = (u32)g_nhelpers + 1;
}

/* The collecting thread's stack drained by it and the helpers together. */
static void drain_shared(void) { shared(mark_round); }

static void drain(void)
{
    gc_work_clock start;
    if (g_nhelpers && G.main.n >= PARALLEL_MIN) drain_shared();
    if (g_breakdown_active && G.main.n) start = gc_work_now();
    else start.wall = 0;
    while (G.main.n) follow(&G.main, G.main.stack[--G.main.n]);
    if (start.wall) gc_work_add(&G.graph_work, start);
}

static void heap_rescan_marked(void);

/* The same, and what an overflow of the stack left unfollowed followed too: with the world stopped. */
static void drain_all(void)
{
    drain();
    if (G.overflow) heap_rescan_marked();
}

/* What the classes hold: statics of reference type, the Class object, the error of a failed initialisation. */
static void class_roots(mg_dvm_class *c, void *user)
{
    marker *k = user ? (marker *)user : &G.main;
    int i;
    k->classes++;
    reach(k, c->mirror);
    reach(k, c->init_error);
    if (!c->statics) return;
    /* (The static slots of references come first: mg_dvm_class.c.) */
    for (i = 0; i < c->nsrefs; i++) reach(k, c->statics[i].l);
}

static void string_root(mg_jobj *s, void *user)
{
    marker *k = user ? (marker *)user : &G.main;
    k->strings++;
    reach(k, s);
}

static void exact_thread_roots(mg_dvm_thread *t, void *user)
{
    (void)user;
    reach_ref(t->pending, NULL);
    reach_ref(t->peer, NULL);
    reach_ref(t->waiting_monitor, NULL);
    reach_ref(t->waiting_on, NULL);
    reach_word(&G.main, (mg_addr)t->scratch.l);
}

/*
 * The threads stopped for this collection, with their registers. They are listed first, then stopped -- and resumed after
 * -- by the collecting thread and its helpers at once: stopping Yandex Maps' 250 threads one after another took 10 to 50 ms
 * of every pause (package 526), a wait for each to be stopped. And each in two halves (mg_thread_suspend_ask, then _wait):
 * every thread asked first, then each waited for, so that they stop at once rather than eight at a time, each worker
 * waiting for one before it asked the next -- the 180 threads of a standalone app took 2.9 ms to stop, at most 75.6, on
 * KVADRA_T (Release 19); 200 on the PC 3.6 ms, with as much again to resume (tools/gc-watch-test.c, stops).
 */
#define MAX_STOPPED 1024
static struct {
    mg_dvm_thread *t;
    mg_thread_regs regs;
    u32 safe_epoch;
    bool safe_frames_stable;
    /* 0 not asked yet; 1 asked (stop or resume); 2 held in its safe region, nothing to wait for; -1 not: gone, or (a resume)
       nothing to wait for. */
    volatile i32 asked;
    /* Held in a safe region rather than stopped (mg_dvm_gc_blocking): let go, not resumed. */
    bool held;
} g_stopped[MAX_STOPPED];
static int g_nstopped, g_nheld;
static volatile i32 g_stop_next, g_wait_next;
static mg_dvm_thread *g_collector;
static bool g_stop_failed;
static bool g_skip_unchanged_frames;
static u32 g_dvm_stacks_skipped;

static char g_stop_failed_why[120];
/*
 * The last stop's: from the first ask to the last thread stopped (its handler's clock, mg_thread_regs), and the last
 * resume's; and the slowest thread when it took over SLOW_TO_STOP_NS, said once the threads go on (slow_stop_said).
 */
#define SLOW_TO_STOP_NS 10000000ull
static u64 g_to_stop_ns, g_resume_ns;
static char g_slow_stop[160];

static void list_thread(mg_dvm_thread *t, void *user)
{
    (void)user;
    if (t == g_collector) return;
    /* A thread that cannot be stopped or whose stack cannot be scanned: no collection, rather than one that misses its roots. */
    if (!t->host || !t->stack_hi || g_nstopped == MAX_STOPPED) {
        char name[48];
        if (!g_stop_failed) {
            mg_dvm_thread_label(t, name, sizeof(name));
            snprintf(g_stop_failed_why, sizeof(g_stop_failed_why), "the thread %s of the runtime's could not be stopped (%s)", name,
                     !t->host ? "the host does not know it" : !t->stack_hi ? "its stack is not known" : "more threads than the collector stops");
        }
        g_stop_failed = true;
        return;
    }
    g_stopped[g_nstopped++].t = t;
}

/*
 * A thread in a safe region (mg_dvm_gc_blocking) held where it waits: its registers are in its frames, from safe_sp up, and
 * it neither stops nor is resumed by a signal. Most of an app's threads wait so -- its pools', its loopers' -- and each
 * stopped by a signal is woken, scheduled, stopped, then woken and scheduled again to go back to its wait.
 */
static bool safe_taken(mg_dvm_thread *t, mg_thread_regs *regs, u32 *safe_epoch, bool *frames_stable)
{
    mg_addr sp;
    *safe_epoch = 0;
    *frames_stable = false;
    if (mg_atomic_cas(&t->safe, 1, 2) != 1) return false;
    sp = t->safe_sp;
    if (sp < t->stack_lo || sp >= t->stack_hi) {
        /* (Not in the stack the collector knows: stopped as any other.) */
        if (mg_atomic_xchg(&t->safe, 1) == 3) mg_futex_wake(&t->safe, true);
        return false;
    }
    *safe_epoch = t->safe_epoch;
    *frames_stable = t->safe_frames_stable;
    regs->sp = sp;
    regs->pc = 0;
    regs->n = 0;
    regs->n_was = 0;
    regs->stopped_ns = mg_time_monotonic_ns();
    return true;
}

static void safe_let_go(mg_dvm_thread *t)
{
    if (mg_atomic_xchg(&t->safe, 1) == 3) mg_futex_wake(&t->safe, true);
}

/*
 * Every register the callers keep anything in is saved in this function's frame first (__builtin_unwind_init; setjmp where
 * there is none), and the frame below it publishes where its own begins: the scan from there up has the callers' frames
 * and those registers -- what Boehm's collector does around a blocking call (GC_do_blocking).
 */
static MG_NOINLINE void blocking_below(mg_dvm_thread *t, void (*fn)(void *), void *arg, bool frames_stable)
{
    volatile mg_addr here = 0;
    u32 epoch = t->safe_epoch + 1;
    if (!epoch) epoch++;
    t->safe_sp = (mg_addr)&here;
    t->safe_epoch = epoch;
    t->safe_frames_stable = frames_stable;
    mg_atomic_xchg(&t->safe, 1);
    fn(arg);
    for (;;) {
        i32 s = mg_atomic_cas(&t->safe, 1, 0);
        if (s == 1) break;
        /* Held: told it waits (3), then waits until the collection lets it go (1). */
        if (s == 2 && mg_atomic_cas(&t->safe, 2, 3) != 2) continue;
        mg_futex_wait(&t->safe, 3, 0);
    }
    here = 1;
}

static MG_NOINLINE void mg_dvm_gc_blocking_impl(mg_dvm_thread *t, void (*fn)(void *), void *arg, bool frames_stable)
{
#if defined(__GNUC__) || defined(__clang__)
    __builtin_unwind_init();
#else
    jmp_buf registers;
    (void)setjmp(registers);
#endif
    if (!t || t->safe || !t->stack_hi) {
        fn(arg);
        return;
    }
    blocking_below(t, fn, arg, frames_stable);
    /* (Not a tail call: this frame, with the registers in it, stays under the scan while the wait lasts.) */
    t->safe_sp = 0;
    t->safe_frames_stable = false;
}

MG_NOINLINE void mg_dvm_gc_blocking(mg_dvm_thread *t, void (*fn)(void *), void *arg)
{
    mg_dvm_gc_blocking_impl(t, fn, arg, false);
}

MG_NOINLINE void mg_dvm_gc_blocking_frames_stable(mg_dvm_thread *t, void (*fn)(void *), void *arg)
{
    mg_dvm_gc_blocking_impl(t, fn, arg, true);
}

static void stop_some(void *arg, int worker)
{
    (void)arg;
    (void)worker;
    for (;;) {
        i32 i = mg_atomic_add(&g_stop_next, 1) - 1;
        if (i >= g_nstopped) break;
        g_stopped[i].held = safe_taken(g_stopped[i].t, &g_stopped[i].regs, &g_stopped[i].safe_epoch,
                                       &g_stopped[i].safe_frames_stable);
        mg_atomic_xchg(&g_stopped[i].asked, g_stopped[i].held ? 2 : mg_thread_suspend_ask(g_stopped[i].t->host) ? 1 : -1);
    }
    for (;;) {
        i32 i = mg_atomic_add(&g_wait_next, 1) - 1, asked;
        if (i >= g_nstopped) return;
        /* (Asked by another worker, maybe not yet.) */
        while (!(asked = mg_atomic_cas(&g_stopped[i].asked, 0, 0))) mg_thread_yield();
        if (asked == 2) continue;
        /* Gone: a thread that ended without the host's hook (one the host did not start). Nothing of it is scanned. */
        if (asked < 0 || !mg_thread_suspend_wait(g_stopped[i].t->host, &g_stopped[i].regs)) g_stopped[i].t = NULL;
    }
}

static void resume_some(void *arg, int worker)
{
    (void)arg;
    (void)worker;
    for (;;) {
        i32 i = mg_atomic_add(&g_stop_next, 1) - 1;
        if (i >= g_nstopped) break;
        if (g_stopped[i].held) {
            safe_let_go(g_stopped[i].t);
            mg_atomic_xchg(&g_stopped[i].asked, -1);
            continue;
        }
        mg_atomic_xchg(&g_stopped[i].asked, mg_thread_resume_ask(g_stopped[i].t->host) ? 1 : -1);
    }
    for (;;) {
        i32 i = mg_atomic_add(&g_wait_next, 1) - 1, asked;
        if (i >= g_nstopped) return;
        while (!(asked = mg_atomic_cas(&g_stopped[i].asked, 0, 0))) mg_thread_yield();
        if (asked > 0) mg_thread_resume_wait(g_stopped[i].t->host);
    }
}

static void round_ready(void)
{
    int i;
    for (i = 0; i < g_nstopped; i++) g_stopped[i].asked = 0;
    g_stop_next = 0;
    g_wait_next = 0;
}

/* Every thread of the runtime's but this one stopped, those gone left out; none when one of them cannot be. */
static void stop_threads(void)
{
    int i, kept = 0, slowest = -1;
    u64 asked;
    if (g_collector) g_collector->gc_skip_frames = false;
    g_nstopped = 0;
    g_nheld = 0;
    g_stop_failed = false;
    g_stop_failed_why[0] = 0;
    g_to_stop_ns = 0;
    mg_dvm_threads_each(list_thread, NULL);
    if (g_stop_failed) {
        g_nstopped = 0;
        return;
    }
    round_ready();
    asked = mg_time_monotonic_ns();
    mg_dvm_gc_share(stop_some, NULL);
    for (i = 0; i < g_nstopped; i++) {
        if (!g_stopped[i].t) continue;
        g_stopped[kept] = g_stopped[i];
        if (g_stopped[kept].held) g_nheld++;
        if (g_stopped[kept].regs.stopped_ns > asked && g_stopped[kept].regs.stopped_ns - asked > g_to_stop_ns) {
            g_to_stop_ns = g_stopped[kept].regs.stopped_ns - asked;
            slowest = kept;
        }
        kept++;
    }
    g_nstopped = kept;
    g_dvm_stacks_skipped = 0;
    for (i = 0; i < g_nstopped; i++) {
        mg_dvm_thread *t = g_stopped[i].t;
        t->gc_skip_frames = g_skip_unchanged_frames && g_stopped[i].held && g_stopped[i].safe_frames_stable &&
                            t->gc_safe_epoch && t->gc_safe_epoch == g_stopped[i].safe_epoch;
        if (t->gc_skip_frames && t->stack) g_dvm_stacks_skipped++;
    }
    /* (Named now, the threads stopped: its name is a Java string of its peer's. Said once they go on.) */
    if (slowest >= 0 && g_to_stop_ns > SLOW_TO_STOP_NS && !g_slow_stop[0]) {
        char name[48];
        mg_dvm_thread_label(g_stopped[slowest].t, name, sizeof(name));
        snprintf(g_slow_stop, sizeof(g_slow_stop), "gc: slow to stop: %s, %.1f ms after the stop was asked, the last of %d threads%s",
                 name, (double)g_to_stop_ns / 1e6, g_nstopped, g_stopped[slowest].t->waiting_monitor ? " (waiting on a monitor)" : "");
    }
}

/* The slowest thread of the last stops, when one took over SLOW_TO_STOP_NS: said with no thread stopped (the log's lock). */
static void slow_stop_said(void)
{
    if (!g_slow_stop[0]) return;
    mg_warn("%s", g_slow_stop);
    g_slow_stop[0] = 0;
}

/*
 * A mutator in a reference barrier may hold an arena or large-object index lock needed by the stopped-world scan.
 */
static void stop_threads_for_gc(void)
{
    mg_dvm_heap_index_lock();
    stop_threads();
    mg_dvm_heap_index_unlock();
}

/* Remember only DVM regions that were held at the first stop; a new wait or a bionic wait is never eligible. */
static void remember_safe_frames(void)
{
    int i;
    for (i = 0; i < g_nstopped; i++) g_stopped[i].t->gc_safe_epoch = 0;
    for (i = 0; i < g_nstopped; i++)
        if (g_stopped[i].held && g_stopped[i].safe_frames_stable)
            g_stopped[i].t->gc_safe_epoch = g_stopped[i].safe_epoch;
}

static void resume_threads(void)
{
    u64 t0 = mg_time_monotonic_ns();
    round_ready();
    mg_dvm_gc_share(resume_some, NULL);
    g_resume_ns = mg_time_monotonic_ns() - t0;
}

/*
 * A thread's frame stack, the registers of every frame, and a margin above the top one for a frame being made: the segments
 * below the current one to where their frames end, and the current one. (Stopped while it moved from one segment to the
 * next, a thread has some of a segment scanned twice, or more than its frames: words, no harm.)
 */
static void scan_frames(mg_dvm_thread *t, void *user)
{
    marker *k = user ? (marker *)user : &G.main;
    mg_dvm_reg *top;
    int i;
    if (!t->stack || t->gc_skip_frames) return;
    for (i = 0; i < t->nsegs && i < DVM_STACK_SEGS; i++) {
        mg_dvm_reg *base = t->segs[i].base, *end = t->segs[i].sp;
        if (base && end > base && end <= base + t->segs[i].committed) scan_words(k, (mg_addr)base, (mg_addr)end);
    }
    top = t->sp + 64 < t->stack + t->stack_committed ? t->sp + 64 : t->stack + t->stack_committed;
    if (top > t->stack) scan_words(k, (mg_addr)t->stack, (mg_addr)top);
}

/* The parts still in use of the stacks a thread went on from (mg_dvm_invoke's on_more_stack): each from where it left it to its top. */
static void outer_stacks_scanned(marker *k, mg_dvm_thread *t)
{
    int j, n = t->nouter;
    for (j = 0; j < n && j < DVM_C_STACKS; j++)
        if (t->outer_hi[j] > t->outer_lo[j]) scan_words(k, t->outer_lo[j], t->outer_hi[j]);
}

static MG_NOINLINE void scan_own_stack(void)
{
    volatile mg_addr here = 0;
    mg_dvm_thread *t = g_collector;
    if (t && t->stack_hi) scan_words(&G.main, (mg_addr)&here, t->stack_hi);
    if (t) outer_stacks_scanned(&G.main, t);
}

/* A stopped thread's registers, and its C stack from where it was stopped to its base (and the stacks it went on from). */
static void stopped_scanned(marker *k, int i)
{
    const mg_thread_regs *r = &g_stopped[i].regs;
    mg_dvm_thread *t = g_stopped[i].t;
    mg_addr lo = t->stack_lo, hi = t->stack_hi;
    int j;
    for (j = 0; j < r->n; j++) reach_word(k, r->r[j]);
    /* (And, of a thread running a signal's handler, the registers of the code the signal interrupted: mg_host.h.) */
    for (j = 0; j < r->n_was; j++) reach_word(k, r->was[j]);
    if (r->sp >= lo && r->sp < hi) scan_words(k, r->sp, hi);
    outer_stacks_scanned(k, t);
}

/*
 * The scans shared, where there are helpers: each thread takes the next stopped thread's registers and C stack, or the next
 * thread's frame stack, and pushes what the words point to, nothing followed (as class_roots_pushed). On the collecting
 * thread alone, the 162 threads of Spotify's process (Google Play services' among them) took 18.8 ms of a collection that
 * stopped it; one alongside the app scans them at both its stops, and the threads were 220 (package 664).
 */
static mg_dvm_thread *g_frames[MAX_STOPPED + 1];
static int g_nframes;
static volatile i32 g_scan_next;

static void frames_listed(mg_dvm_thread *t, void *user)
{
    if (g_nframes < (int)MG_COUNT(g_frames)) g_frames[g_nframes++] = t;
    else *(bool *)user = true;
}

static void stacks_round(void *arg, int worker)
{
    marker *k = &g_markers[worker];
    (void)arg;
    for (;;) {
        i32 p = mg_atomic_add(&g_scan_next, 1) - 1;
        if (p < g_nstopped) stopped_scanned(k, p);
        else if (p < g_nstopped + g_nframes) scan_frames(g_frames[p - g_nstopped], k);
        else break;
    }
    pool_put(k);
}

static void conservative_roots(void)
{
    int i;
    jmp_buf registers;
    bool over = false;
    /* The collector's own registers, onto its stack, and its stack from here to its base. */
    if (setjmp(registers) == 0) scan_own_stack();
    if (g_nhelpers) {
        g_nframes = 0;
        mg_dvm_threads_each(frames_listed, &over);
        if (!over) {
            g_scan_next = 0;
            shared(stacks_round);
            G.main.n = g_npool;
            return;
        }
    }
    for (i = 0; i < g_nstopped; i++) stopped_scanned(&G.main, i);
    mg_dvm_threads_each(scan_frames, NULL);
}

static void heap_rescan_marked(void);

/* A cleared reference with a queue joins the circular list the reference thread will hand to ReferenceQueue.enqueuePending. */
static void enqueue(mg_jobj *r)
{
    mg_jvalue *slots = mg_dvm_slots(r), *head;
    if (g_queue < 0 || !slots[g_queue].l) return;
    if (!g_pending_refs) {
        slots[g_pending_next].l = r;
        g_pending_refs = r;
    } else {
        /* Into the ring, after its head. */
        head = mg_dvm_slots(g_pending_refs);
        slots[g_pending_next].l = head[g_pending_next].l;
        head[g_pending_next].l = r;
    }
    G.enqueued++;
}

/*
 * After the strong marking: soft references' referents were followed with it unless soft ones are being cleared
 * (G.soft_kept); weak (and cleared soft) references whose referent nothing else reached are cleared and enqueued; objects
 * to finalize that nothing reached are kept for their finalize(), with everything they reach; then phantom references
 * whose referent is still not reached are cleared and enqueued -- Java's order.
 */
static void process_references(void)
{
    u32 i;
    for (i = 0; i < (u32)G.nfound; i++) {
        mg_jobj *r = G.found[i];
        mg_jvalue *slots = mg_dvm_slots(r);
        if (mg_dvm_class_of(r)->gc_ref == 3 || !slots[g_referent].l || mg_dvm_heap_is_marked(slots[g_referent].l)) continue;
        slots[g_referent].l = NULL;
        G.cleared++;
        enqueue(r);
    }
    /*
     * Finalizable objects nothing reached: to finalize, and so reached (with what they reach) until that is done. One there
     * is no room to queue for (its list could not grow) is kept as it is, reached, for a later collection: freed on its
     * list, it would have been finalized later at an address another object had by then.
     */
    for (i = 0; i < g_nfinalizable;) {
        mg_jobj *o = g_finalizable[i];
        if (mg_dvm_heap_is_marked(o)) {
            i++;
            continue;
        }
        if (g_nto_finalize == g_cap_to_finalize) {
            reach_ref(o, NULL);
            i++;
            continue;
        }
        g_to_finalize[g_nto_finalize++] = o;
        g_finalizable[i] = g_finalizable[--g_nfinalizable];
        G.finalizable++;
        reach_ref(o, NULL);
    }
    drain_all();
    for (i = 0; i < (u32)G.nfound; i++) {
        mg_jobj *r = G.found[i];
        mg_jvalue *slots = mg_dvm_slots(r);
        if (mg_dvm_class_of(r)->gc_ref != 3 || !slots[g_referent].l || mg_dvm_heap_is_marked(slots[g_referent].l)) continue;
        slots[g_referent].l = NULL;
        G.cleared++;
        enqueue(r);
    }
}

/* Everything reachable marked; the counts in G. With the runtime's locks held and the other threads stopped. */
/* A root of a kind counted apart (G.strings, G.jni_roots, by `user`). */
static void reach_counted(mg_jobj *o, void *user)
{
    (*(u32 *)user)++;
    reach(&G.main, o);
}

static void mark(void)
{
    u32 i;
    u64 t0 = mg_time_monotonic_ns(), t1, t2;
    gc_work_clock roots_start;
    /*
     * The classes and the interned strings, among them every DEX file's string constants resolved (mg_dvm_const_string keeps
     * the interned copy: those files' tables of them, a word for every string they have, are not walked). With helpers
     * they are shared, after the other roots ("the exact roots ... shared").
     */
    G.roots_shared = g_nhelpers > 0;
    if (!G.roots_shared) {
        if (g_breakdown_active) roots_start = gc_work_now();
        mg_dvm_each_linked_locked(class_roots, NULL);
        t1 = mg_time_monotonic_ns();
        G.classes_ns = t1 - t0;
        mg_dvm_interned_each(string_root, NULL);
        t2 = mg_time_monotonic_ns();
        G.strings_ns = t2 - t1;
        if (g_breakdown_active) gc_work_add(&G.root_work, roots_start);
    }
    mg_dvm_threads_each(exact_thread_roots, NULL);
    mg_dvm_proxy_roots(reach_ref, NULL);
    mg_dvm_hook_roots(reach_ref, NULL);
    mg_dvm_object_roots(reach_ref, NULL);
    t1 = mg_time_monotonic_ns();
    mg_jni_gc_roots(reach_counted, &G.jni_roots);
    G.jni_ns = mg_time_monotonic_ns() - t1;
    for (i = 0; i < (u32)g_nroots && i < MAX_ROOTS; i++)
        if (g_roots[i]) reach_ref(*g_roots[i], NULL);
    /* What waits for the reference thread: objects to finalize, and the references it has not handed on yet. */
    for (i = 0; i < g_nto_finalize; i++) reach_ref(g_to_finalize[i], NULL);
    reach_ref(g_pending_refs, NULL);
    G.roots_ns = mg_time_monotonic_ns() - t0;
    if (G.roots_shared) {
        t1 = mg_time_monotonic_ns();
        g_root_next = 0;
        g_root_class_parts = (mg_dvm_class_buckets() + ROOT_BUCKETS - 1) / ROOT_BUCKETS;
        g_root_string_parts = (mg_dvm_interned_slots() + ROOT_SLOTS - 1) / ROOT_SLOTS;
        shared(roots_round);
        G.classes_ns = mg_time_monotonic_ns() - t1;
    }
    G.classes = G.main.classes;
    G.strings = G.main.strings;
    drain();
    /* What only the conservative scans find, counted apart: the next phone log says how much that is. */
    G.main.counting_conservative = true;
    t1 = mg_time_monotonic_ns();
    conservative_roots();
    G.stacks_ns = mg_time_monotonic_ns() - t1;
    drain();
    G.main.counting_conservative = false;
    while (G.overflow) {
        G.overflow = false;
        heap_rescan_marked();
    }
}

/* The mark stack ran out: every marked object's references followed again, until a pass marks nothing new. */
static void heap_rescan_marked(void)
{
    u64 before;
    do {
        before = G.main.marked;
        G.overflow = false;
        G.rescans++;
        mg_dvm_heap_each_marked(follow_main);
        drain();
    } while (G.main.marked != before || G.overflow);
}

void mg_dvm_gc_thread_gone(mg_dvm_thread *t) { (void)t; }

/* ---------------------------------------------------------- a collection */

static mg_lock g_gc_lock = MG_LOCK_INIT;
static MG_THREAD_LOCAL bool t_collecting;
/* The thread of collections alongside the app (cycle_main). */
static MG_THREAD_LOCAL bool t_cycle;
static bool g_enabled, g_poison;
/*
 * When the next collection is due: bytes made since the last one, and native bytes registered since (VMRuntime, bitmaps).
 * Bytes, not rounded: most objects are a few dozen of them. A sum stops short of 2 GB, which no budget comes near. What a
 * collection alongside the app finds made while it marked stays counted for the next one (collect_alongside).
 */
#define MIN_BUDGET (8u << 20)
static volatile i32 g_since, g_native_since;
static u64 g_budget = MIN_BUDGET, g_min_budget = MIN_BUDGET;
/* What lived through the last collection as it traced it (the base of the budget, budget_after); 0 before the first. */
static u64 g_live;
/*
 * The process's free addresses after the last collection, on a 32-bit host (addresses_measured; 0 not known), by which the
 * budget is bounded and, short of them, collections stop the app (addresses_short). A test's probe stands for them where
 * set (mg_dvm_gc_set_address_probe).
 */
static u64 g_addresses_free, g_addresses_at;
static u64 (*g_address_probe)(void);
#define ADDR_KEEP (192ull << 20)       /* the addresses a budget leaves free at least: others' (stacks, textures, the shell's) */
#define ADDR_SHORT (128ull << 20)      /* the free addresses below which collections stop the app while they mark */
/* For the frame meter and the log: collections made, and the time the world stood still in them. */
static volatile i32 g_collections;
static u64 g_pause_ns;
static volatile i32 g_busy;

bool mg_dvm_gc_busy(void) { return g_busy != 0; }

void mg_dvm_gc_enable(bool on) { g_enabled = on; }
void mg_dvm_gc_set_poison(bool on) { g_poison = on; }

void mg_dvm_gc_set_min_budget(u64 bytes)
{
    g_min_budget = bytes;
    g_budget = bytes;
}

u64 mg_dvm_gc_budget(void) { return g_budget; }

void mg_dvm_gc_totals(u64 *collections, u64 *pause_ns)
{
    if (collections) *collections = (u64)(u32)g_collections;
    if (pause_ns) *pause_ns = g_pause_ns;
}

static void count(volatile i32 *sum, u64 bytes)
{
    if (bytes > 0x40000000u) bytes = 0x40000000u;
    if (mg_atomic_add(sum, (i32)bytes) < 0) mg_atomic_xchg(sum, 0x7FFFFFFF);
}

void mg_dvm_gc_native(i64 bytes)
{
    /* Only what grows counts toward the next collection; what is freed is freed. */
    if (bytes > 0) count(&g_native_since, (u64)bytes);
}

static u64 made_since(void) { return (u64)(u32)g_since + (u64)(u32)g_native_since; }
static bool due(void) { return made_since() >= g_budget; }

void mg_dvm_gc_set_address_probe(u64 (*free_bytes)(void))
{
    g_address_probe = free_bytes;
    g_addresses_at = 0;
    g_addresses_free = free_bytes ? free_bytes() : 0;
}

/*
 * The process's free addresses, after a collection's sweep (and its arenas given back), at most once a second: on a 32-bit
 * host, whose 2 GB the heap shares with everything else -- views of the APKs, native libraries, thread stacks, Go's heap,
 * the WebView's -- and where the next allocation of anyone's wants a stretch of them free. It walks the address space
 * (mg_host_address_space), a few milliseconds.
 */
static void addresses_measured(void)
{
    u32 free_mb = 0, largest = 0, reserved = 0, committed = 0;
    u64 now = mg_time_monotonic_ns();
    if (g_address_probe) {
        g_addresses_free = g_address_probe();
        return;
    }
    if (sizeof(void *) != 4 || (g_addresses_at && now - g_addresses_at < 1000000000ull)) return;
    g_addresses_at = now;
    if (mg_host_address_space(&free_mb, &largest, &reserved, &committed)) g_addresses_free = (u64)free_mb << 20;
}

/* Short of addresses: collections due to allocation stop the app while they mark, which leaves nothing made meanwhile to keep. */
static bool addresses_short(void) { return g_addresses_free && g_addresses_free < ADDR_SHORT; }

/*
 * What may be made before the next collection, `live` having lived through this one as it traced it: half of it, at least
 * the least; and no more than half of what the machine has free beyond KEEP_FREE (g_pressed) -- where the host does not say,
 * a third of what is left of the app's limit; and, the process's free addresses known, no more than a quarter of them beyond
 * ADDR_KEEP: the heap holds what lives, a budget made before a collection and up to a budget more made while it marks
 * (mg_dvm_gc), and empty arenas for the next (mg_dvm_heap_trim).
 */
static u64 budget_after(u64 live)
{
    const u64 available = mg_mem_available();
    u64 budget = live / 2 > g_min_budget ? live / 2 : g_min_budget, room = ~(u64)0;
    if (available) {
        room = available > KEEP_FREE ? (available - KEEP_FREE) / 2 : 0;
    } else {
        const u64 limit = mg_mem_limit(), used = mg_mem_usage();
        if (limit) room = used < limit ? (limit - used) / 3 : 0;
    }
    if (g_addresses_free) {
        u64 addresses = g_addresses_free > ADDR_KEEP ? (g_addresses_free - ADDR_KEEP) / 4 : 0;
        if (addresses < room) room = addresses;
    }
    if (budget > room) budget = room > g_min_budget ? room : g_min_budget;
    return budget;
}

/*
 * After a sweep, with the heap's lock held: the budget from what lived as traced (`live`, which is what a collection
 * alongside the app found reachable, not the heap's whole: what was made while it marked is kept by it, made marked, and
 * counted toward the next one instead -- it is mostly the next one's garbage); and the arenas left empty past what that
 * budget wants given back (mg_dvm_heap_trim). WhatsApp's collections each took what the heap held after them for what
 * lived, 100 to 320 MB of it made while they marked for 4 to 16 s, for some 95 MB that lived: budgets of 50 to 128 MB, three
 * of which the app's threads made before they waited, and the heap grew to 565 MB of blocks (HP Elite x3, 0.1.0.671).
 */
static u32 budget_set(u64 live)
{
    g_live = live;
    g_budget = budget_after(live);
    return mg_dvm_heap_trim(2 * g_budget);
}

u64 mg_dvm_gc_live(void) { return g_live; }

bool mg_dvm_gc_counted(size_t bytes)
{
    if (!g_enabled || !g_dvm.running || t_collecting) return false;
    count(&g_since, bytes);
    return due();
}

/*
 * The threads that made the most since the last collection, with the world stopped: the line says whose objects the
 * collections are for. Yandex Maps' made some 50 MB every 3 s, a collection of 200 ms each time, and its main thread made
 * a few of them (package 533).
 */
#define MAKERS 3
typedef struct makers {
    mg_dvm_thread *t[MAKERS];
    u64 bytes[MAKERS], all;
} makers;

static void note_maker(mg_dvm_thread *t, void *user)
{
    makers *k = (makers *)user;
    u64 made = t->made_bytes - t->made_at_gc;
    int i, j;
    t->made_at_gc = t->made_bytes;
    k->all += made;
    for (i = 0; i < MAKERS && (k->t[i] && k->bytes[i] >= made); i++);
    if (i == MAKERS || !made) return;
    for (j = MAKERS - 1; j > i; j--) {
        k->t[j] = k->t[j - 1];
        k->bytes[j] = k->bytes[j - 1];
    }
    k->t[i] = t;
    k->bytes[i] = made;
}

static void say_makers(char *out, size_t n)
{
    makers k;
    size_t at = 0;
    int i;
    memset(&k, 0, sizeof(k));
    out[0] = 0;
    mg_dvm_threads_each(note_maker, &k);
    for (i = 0; i < MAKERS && k.t[i] && at + 60 < n; i++) {
        char name[48];
        mg_dvm_thread_label(k.t[i], name, sizeof(name));
        at += (size_t)snprintf(out + at, n - at, "%s%s %.1f MB", i ? ", " : "", name, (double)k.bytes[i] / 1048576.0);
    }
    if (at && at + 30 < n) snprintf(out + at, n - at, " (of %.1f MB)", (double)k.all / 1048576.0);
}

/* The world stopped, everything reachable marked; `sweep`: and what is not, freed. False when not every thread could be stopped. */
static void reference_work(void);

static u64 g_large_said_ns;
/*
 * And what all the live objects are, by class (mg_dvm_heap_class_report): said when they take 48 MB or more and 16 MB more
 * than when it was last said, at most once a minute -- some 1.5 million objects counted while the heap is locked.
 */
static u64 g_classes_said_ns, g_classes_said_live;
static bool classes_report(char *out, size_t cap, u64 now, u64 live)
{
    if (now - g_classes_said_ns < 60000000000ull || live < g_classes_said_live + ((u64)16 << 20)) return false;
    if (!mg_dvm_heap_class_report(out, cap, 10, (u64)48 << 20)) return false;
    g_classes_said_ns = now;
    g_classes_said_live = live;
    return true;
}

static bool cycle_busy(void);

/*
 * What marking needs, before anything is stopped (with the runtime's locks held): the mark stack and the list of references
 * found, the collector's own, grown to what the heap has where that can be had (marking_room); and room for every
 * finalizable object to be found unreachable. G made ready to mark.
 */
static void marking_ready(u32 objects, u32 refs)
{
    marking_room(objects, refs);
    if (g_cap_to_finalize < g_nto_finalize + g_nfinalizable) {
        mg_jobj **grown = (mg_jobj **)realloc(g_to_finalize, sizeof(*grown) * ((size_t)g_nto_finalize + g_nfinalizable + 64));
        if (grown) {
            g_to_finalize = grown;
            g_cap_to_finalize = g_nto_finalize + g_nfinalizable + 64;
        }
    }
    memset(&G, 0, sizeof(G));
    G.root_work.cpu_available = G.graph_work.cpu_available = true;
    G.main.stack = g_mark;
    G.main.cap = g_mark_cap;
    G.markers = 1;
    G.found = (mg_jobj **)g_found;
    G.cap_found = g_found_cap;
}

/* Why the last stop failed (list_thread), said after the threads go on: the thread that could not be stopped and why. */
static void stop_failed_said(const char *reason)
{
    mg_warn("gc: %s: not collected: %s", reason, g_stop_failed_why[0] ? g_stop_failed_why : "a thread of the runtime's could not be stopped");
}

static void pause_interval(const char *mode, u64 request, u64 stop, u64 stopped, u64 resumed, u64 unlocked, bool ok)
{
    mg_info("gc interval: mode=%s request_ns=%llu stop_begin_ns=%llu stopped_ns=%llu resumed_ns=%llu heap_unlocked_ns=%llu ok=%u",
            mode, (unsigned long long)request, (unsigned long long)stop, (unsigned long long)stopped,
            (unsigned long long)resumed, (unsigned long long)unlocked, (unsigned)ok);
}

static bool collect(const char *reason, bool sweep, mg_dvm_gc_result *out)
{
    char large[600], classes[900];
    u64 t0, t1 = 0, t2 = 0, t3, stop_begin, heap_unlocked;
    u32 objects;
    bool ok, clear_soft = !strcmp(reason, "out of memory");
    u32 collector_id;
    bool collector_main = t_main;
    large[0] = classes[0] = 0;
    memset(out, 0, sizeof(*out));
    if (!g_dvm.running || t_collecting) {
        mg_strlcpy(out->not_collected, !g_dvm.running ? "the runtime is not running" : "this thread is collecting already", sizeof(out->not_collected));
        return false;
    }
    /*
     * A collection alongside the app under way takes the runtime's lock at its stops: a thread that holds it does not wait
     * for that collection (which holds the collector's lock throughout), nothing collected.
     */
    if (cycle_busy() && mg_dvm_lock_mine()) {
        mg_strlcpy(out->not_collected, "this thread holds the runtime's lock while a collection alongside the app is under way",
                   sizeof(out->not_collected));
        return false;
    }
    mg_lock_acquire(&g_gc_lock);
    /* (Under the collector's lock: two threads that collect at once for the first time start one set of helpers.) */
    helpers_start();
    /* Two threads that found it due at once: the second has nothing left to do. */
    if (sweep && !strcmp(reason, "allocation") && !due()) {
        mg_lock_release(&g_gc_lock);
        return true;
    }
    t_collecting = true;
    g_busy = 1;
    g_counting = true;
    t0 = mg_time_monotonic_ns();
    g_collector = mg_dvm_self();
    collector_id = g_collector ? g_collector->id : 0;
    mg_dvm_lock();
    mg_jni_gc_lock(true);
    mg_lock_acquire(&g_final_lock);
    mg_dvm_heap_lock();
    objects = mg_dvm_heap_objects();
    marking_ready(objects, references_now());
    G.soft_kept = sweep && !clear_soft;
    stop_begin = mg_time_monotonic_ns();
    stop_threads();
    t1 = mg_time_monotonic_ns();
    ok = !g_stop_failed;
    if (!ok) mg_strlcpy(out->not_collected, g_stop_failed_why, sizeof(out->not_collected));
    if (ok) {
        if (sweep) say_makers(out->makers, sizeof(out->makers));
        mg_dvm_heap_clear_marks();
        g_breakdown_active = sweep;
        mark();
        g_breakdown_active = false;
        /* A census decides nothing: what it found stays as it is. */
        if (sweep && g_referent >= 0) process_references();
    }
    resume_threads();
    t2 = mg_time_monotonic_ns();
    out->objects = objects;
    out->live_objects = G.main.marked;
    out->live_bytes = G.main.marked_bytes;
    out->conservative = G.main.conservative;
    out->conservative_bytes = G.main.conservative_bytes;
    out->markers = G.markers;
    out->roots_ns = G.roots_ns;
    out->stacks_ns = G.stacks_ns;
    out->classes_ns = G.classes_ns;
    out->strings_ns = G.strings_ns;
    out->jni_ns = G.jni_ns;
    out->classes = G.classes;
    out->strings = G.strings;
    out->jni_roots = G.jni_roots;
    out->roots_shared = G.roots_shared;
    out->threads_stopped = (u32)g_nstopped;
    out->threads_held = (u32)g_nheld;
    out->stop_ns = t1 - t0;
    out->mark_ns = t2 - t1;
    out->to_stop_ns = g_to_stop_ns;
    out->resume_ns = g_resume_ns;
    out->mark_peak = G.peak;
    out->mark_room = G.main.cap;
    out->mark_overflowed = G.rescans > 0;
    mg_lock_release(&g_final_lock);
    mg_jni_gc_lock(false);
    mg_dvm_unlock();
    /* The others go on; the heap stays locked while what nothing reached is freed, so nothing is made meanwhile. */
    if (ok && sweep) {
        out->sweepers = mg_dvm_heap_sweep(mg_dvm_object_dying, g_poison, &out->freed_objects, &out->freed_bytes);
        t3 = mg_time_monotonic_ns();
        out->sweep_ns = t3 - t2;
        /*
         * Half what lived: three quarters had Play Store with Google Play services at 350 MB of heap before each collection,
         * for 200 that lived, in a process whose 2 GB the WebView needs too. (Nothing was made while it marked.)
         */
        out->arenas_released = budget_set(out->live_bytes);
        mg_atomic_xchg(&g_since, 0);
        mg_atomic_xchg(&g_native_since, 0);
        /* What the large objects are, when they are many (at most once in 30 s): Play Store's took 156 MB. */
        if (t3 - g_large_said_ns > 30000000000ull && mg_dvm_heap_large_report(large, sizeof(large), 6)) g_large_said_ns = t3;
        classes_report(classes, sizeof(classes), t3, out->live_bytes);
    }
    mg_dvm_heap_unlock();
    heap_unlocked = mg_time_monotonic_ns();
    g_busy = 0;
    slow_stop_said();
    if (sweep) pause_interval("stw", t0, stop_begin, t1, t2, heap_unlocked, ok);
    if (ok && sweep) {
        u64 other_roots = G.roots_ns;
        if (!G.roots_shared && other_roots >= G.classes_ns + G.strings_ns)
            other_roots -= G.classes_ns + G.strings_ns;
        mg_info("gc breakdown: request_ns=%llu collector_id=%u main=%u root_segments=%u root_wall_sum_ms=%.3f root_cpu_sum_ms=%.3f"
                " graph_segments=%u graph_wall_sum_ms=%.3f graph_cpu_sum_ms=%.3f other_roots_ms=%.3f stacks_ms=%.3f cpu_available=%u wait_available=0",
                (unsigned long long)t0, (unsigned)collector_id, (unsigned)collector_main,
                (unsigned)G.root_work.segments, (double)G.root_work.wall_ns / 1e6, (double)G.root_work.cpu_ns / 1e6,
                (unsigned)G.graph_work.segments, (double)G.graph_work.wall_ns / 1e6, (double)G.graph_work.cpu_ns / 1e6,
                (double)other_roots / 1e6, (double)G.stacks_ns / 1e6,
                (unsigned)(G.root_work.cpu_available && G.graph_work.cpu_available));
    }
    if (large[0]) mg_info("gc: the large objects (over 2 KB each) by class: %s", large);
    if (classes[0]) mg_info("gc: the live objects by class: %s", classes);
    if (ok) {
        mg_atomic_add(&g_collections, 1);
        g_pause_ns += out->stop_ns + out->mark_ns + out->sweep_ns;
    }
    g_collector = NULL;
    t_collecting = false;
    out->cleared = G.cleared;
    out->enqueued = G.enqueued;
    out->to_finalize = G.finalizable;
    if (ok && sweep) {
        /* The addresses as the sweep left them, and the budget no more than they allow. */
        addresses_measured();
        if (budget_after(g_live) < g_budget) g_budget = budget_after(g_live);
    }
    mg_lock_release(&g_gc_lock);
    /* Work for the reference thread: wake it, and start it the first time. */
    if (ok && (g_pending_refs || g_nto_finalize)) reference_work();
    return ok;
}

bool mg_dvm_gc_census(mg_dvm_gc_result *out)
{
    mg_dvm_gc_alongside_wait();
    return collect("census", false, out);
}

/* ------------------------------------------------- marking alongside the app */

/*
 * A collection due to allocation marks alongside the app: the world stops twice, briefly, and the marking between is done by
 * the collector's own thread and its helpers while the app runs. Yandex Maps' collections stopped it for 150 to 250 ms
 * every few seconds while its map was moved, most of it marking 700,000 objects (package 537).
 *
 *  - Just before it, the app running: the arenas' write watch started again (mg_dvm_heap_watch_restart).
 *  - The first stop: the marks cleared (unless a sweep left them so), new objects made marked from now on (they live:
 *    mg_dvm_heap_alloc_black), and every root pushed -- the classes' statics, the interned strings, the threads', the JNI
 *    layer's, C's, the frames and C stacks scanned conservatively -- nothing followed yet.
 *  - Alongside: everything they reach marked, by the helpers too, while the app's threads run and make objects.
 *  - The second stop: every root pushed again (the interned strings excepted: roots_pushed), and every marked object on a
 *    page of the heap written since the first stop followed again where page write-watch is available. Without it, the
 *    software barrier follows objects with changed references and objects allocated during marking. Marked large objects and
 *    objects with fields by name (memory nothing watches) are followed too, then everything that reaches marked; the
 *    references decided about, as in a stopped collection. Then the sweep, the heap locked, as before.
 *
 * Where the host does not watch pages for writes, the software barrier records objects whose references changed; the second
 * stop follows those objects instead of rescanning every page. A collection that cannot stop every thread at its second stop
 * is given up, nothing freed.
 */
static volatile i32 g_alongside_on = -1;     /* -1: not decided yet (environment and the flag no-concurrent-gc) */
static mg_lock g_cycle_lock = MG_LOCK_INIT;
static mg_cond g_cycle_wake = MG_COND_INIT, g_cycle_done = MG_COND_INIT;
static volatile bool g_cycle_asked, g_cycle_running;
static bool g_cycle_thread;
static u64 g_cycles;
typedef struct explicit_cycle {
    bool done, ok;
} explicit_cycle;
static explicit_cycle *g_explicit_cycle;

void mg_dvm_gc_set_alongside(bool on) { mg_atomic_xchg(&g_alongside_on, on ? 1 : 0); }

static bool alongside_on(void)
{
    /* (MEGLER_GC_ALONGSIDE=1 turns it on where nothing is watched: the tests' whole runs so.) */
    if (g_alongside_on < 0) {
        const char *forced = getenv("MEGLER_GC_ALONGSIDE");
        mg_atomic_xchg(&g_alongside_on, (forced && forced[0] == '1') || !mg_flag("no-concurrent-gc") ? 1 : 0);
    }
    return g_alongside_on > 0;
}

/* Every root, pushed (not followed): the classes and the interned strings, the other exact roots, the conservative scans. */
/*
 * The classes' statics and the interned strings pushed by the collecting thread and the helpers at once, nothing followed,
 * into the collecting thread's stack. One thread pushing them took some 40 ms of each stop of Yandex Maps' (package 539).
 */
static void class_roots_pushed(bool classes, bool strings)
{
    if (!classes && !strings) return;
    if (!g_nhelpers) {
        if (classes) mg_dvm_each_linked_locked(class_roots, NULL);
        if (strings) mg_dvm_interned_each(string_root, NULL);
        return;
    }
    g_root_next = 0;
    g_root_class_parts = classes ? (mg_dvm_class_buckets() + ROOT_BUCKETS - 1) / ROOT_BUCKETS : 0;
    g_root_string_parts = strings ? (mg_dvm_interned_slots() + ROOT_SLOTS - 1) / ROOT_SLOTS : 0;
    g_roots_only = true;
    shared(roots_round);
    g_roots_only = false;
    G.main.n = g_npool;
}

/* What a stop's roots took, for the line of a collection alongside the app. */
typedef struct roots_took {
    u64 classes_ns, exact_ns, jni_ns, stacks_ns;
    u32 dirty_classes;                 /* the classes read again at the second stop (ROOTS_DIRTY_CLASSES) */
} roots_took;

/* Which classes' statics a stop's roots take: none (the first stop's, classes_alongside), every class's, or those changed. */
enum { ROOTS_NO_CLASSES, ROOTS_ALL_CLASSES, ROOTS_DIRTY_CLASSES };

static void class_stopped_in(mg_dvm_thread *t, void *user);
static u32 dirty_classes_take(void (*fn)(mg_dvm_class *c, void *user));

/*
 * Every root pushed, nothing followed. `classes`: the classes' statics too (ROOTS_ALL_CLASSES, at the second stop where
 * the heap's write watch found the changes; ROOTS_DIRTY_CLASSES, those of the classes the barrier noted and of the static
 * store each thread was stopped in), and `strings` the interned strings -- at the second stop; the first leaves both to
 * classes_alongside. At the second every string the table holds is marked already (one put in meanwhile is marked as it
 * is put, mg_dvm_intern_string), and reading the table again went over Spotify's 60,000 strings and the slots between
 * them for nothing (package 664).
 */
static void roots_pushed(roots_took *took, int classes, bool strings)
{
    u64 t0 = mg_time_monotonic_ns(), t1, t2;
    u32 i;
    if (classes == ROOTS_DIRTY_CLASSES) {
        mg_dvm_threads_each(class_stopped_in, NULL);
        took->dirty_classes = dirty_classes_take(class_roots);
    }
    class_roots_pushed(classes == ROOTS_ALL_CLASSES, strings);
    t1 = mg_time_monotonic_ns();
    mg_dvm_threads_each(exact_thread_roots, NULL);
    mg_dvm_proxy_roots(reach_ref, NULL);
    mg_dvm_hook_roots(reach_ref, NULL);
    mg_dvm_object_roots(reach_ref, NULL);
    t2 = mg_time_monotonic_ns();
    mg_jni_gc_roots(reach_counted, &G.jni_roots);
    took->jni_ns = mg_time_monotonic_ns() - t2;
    for (i = 0; i < (u32)g_nroots && i < MAX_ROOTS; i++)
        if (g_roots[i]) reach_ref(*g_roots[i], NULL);
    for (i = 0; i < g_nto_finalize; i++) reach_ref(g_to_finalize[i], NULL);
    reach_ref(g_pending_refs, NULL);
    t2 = mg_time_monotonic_ns();
    took->classes_ns = t1 - t0;
    took->exact_ns = t2 - t1;
    G.main.counting_conservative = true;
    conservative_roots();
    G.main.counting_conservative = false;
    took->stacks_ns = mg_time_monotonic_ns() - t2;
}

/* The runtime's locks the collection holds while the world is stopped, so that no stopped thread holds one. */
static void locks_take(void)
{
    mg_dvm_lock();
    mg_jni_gc_lock(true);
    mg_lock_acquire(&g_final_lock);
    mg_dvm_heap_lock();
}

static void locks_give(bool heap_too)
{
    mg_lock_release(&g_final_lock);
    mg_jni_gc_lock(false);
    mg_dvm_unlock();
    if (heap_too) mg_dvm_heap_unlock();
}

/*
 * The second stop's written pages shared: each thread takes the next arena, follows the marked objects on its written pages
 * into its own stack, and then marks with the others from there (mark_shared). What the app made while the marking went on
 * is on such pages, made marked, and is followed there: on the collecting thread alone, the 12,000 pages Spotify wrote while
 * its first collections marked took 270 to 335 ms of their second stops on a Lumia 650 (package 665). An arena at a time,
 * nothing allocated: a list of every page the heap had was made for them at each second stop.
 */
static u32 g_written_arenas;
static volatile i32 g_written_next, g_written_pages;

static void written_round(void *arg, int worker)
{
    marker *k = &g_markers[worker];
    (void)arg;
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&g_written_next, 1) - 1);
        if (at >= g_written_arenas) break;
        mg_atomic_add(&g_written_pages, (i32)mg_dvm_heap_written_in(at, follow_by, k));
    }
    mark_shared(k);
}

static void follow_with_fields(void)
{
    u32 i;
    mg_lock_acquire(&g_fields_lock);
    for (i = 0; i < g_nwith_fields; i++)
        if (mg_dvm_heap_is_marked(g_with_fields[i])) follow(&G.main, g_with_fields[i]);
    mg_lock_release(&g_fields_lock);
}

static void follow_pending(void *o, void *user)
{
    marker *k = (marker *)user;
    if (mg_dvm_heap_is_marked(o)) follow(k, o);
}

/*
 * The second stop's changed objects shared, as the written pages are: each thread takes the next part -- the large objects
 * first, then an arena at a time -- follows the objects the barrier noted there into its own stack, and then marks with the
 * others from there (mark_shared). On the collecting thread alone, Aurora Store's 17,000 (up to 140,000) changed objects
 * took 6.5 ms (up to 28) of its second stops on a KVADRA_T (package 18).
 */
static volatile i32 g_changed_next, g_changed_count, g_changed_fresh;

static void pending_round(void *arg, int worker)
{
    marker *k = &g_markers[worker];
    (void)arg;
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&g_changed_next, 1) - 1), fresh = 0, n;
        if (at > g_written_arenas) break;
        n = at ? mg_dvm_heap_pending_in(at - 1, follow_pending, k, &fresh) : mg_dvm_heap_pending_large(follow_pending, k, &fresh);
        if (n) mg_atomic_add(&g_changed_count, (i32)n);
        if (fresh) mg_atomic_add(&g_changed_fresh, (i32)fresh);
    }
    mark_shared(k);
}

/*
 * A reference store's barrier while a collection marks alongside the app, in two halves around the store. Before it, the
 * thread's slot is kept in it (gc_slot): stopped between the store and the end, its object is noted at the second stop.
 * After it, a full fence and the object noted (pending): noted after the store, not before, because the collector may
 * take the note (mg_dvm_heap_preclean) and read the object between the two, and would read the old reference. The
 * fence: the note's fast path reads the bit, and that read must not come before the store. A thread the runtime does not
 * know notes it before as well.
 */
void mg_dvm_gc_ref_barrier(void *slot)
{
    mg_dvm_thread *t;
    if (!g_barrier_active) return;
    t = mg_dvm_self_existing();
    if (t) t->gc_slot = slot;
    else mg_dvm_heap_note_pending(slot);
}

void mg_dvm_gc_ref_barrier_end(void *slot)
{
    mg_dvm_thread *t;
    if (!g_barrier_active) return;
    mg_atomic_fence();
    mg_dvm_heap_note_pending(slot);
    t = mg_dvm_self_existing();
    if (t) t->gc_slot = NULL;
}

/*
 * Made while it marks: followed at the second stop only, since the runtime fills what it makes without a barrier. Not
 * noted when it can hold no reference (a string, an array of primitives, an object of a class without reference slots):
 * following it does nothing (follow), and fields by name are followed again anyway (follow_with_fields).
 */
void mg_dvm_gc_alloc_barrier(mg_jobj *o)
{
    mg_dvm_class *c;
    if (!g_barrier_active || o->kind == MG_J_STRING || o->kind == MG_J_PRIM_ARRAY) return;
    c = MG_DVM_OBJ(o)->cls;
    if (o->kind != MG_J_OBJ_ARRAY && c && c->ref_slots_ready && c->nref_slots == 0) return;
    mg_dvm_heap_note_fresh(o);
}

/*
 * The classes whose statics, Class object or initialisation's error were stored while it marks: the second stop reads
 * these again, not every class's (3 to 4 ms of it on a KVADRA_T for Aurora Store's and Bandcamp's 10,000 classes, package
 * 18). Each is in it once (gc_dirty), pushed with a compare-and-swap; the first stop empties it.
 */
static mg_dvm_class *volatile g_dirty_classes;

static void class_dirty(mg_dvm_class *c)
{
    mg_dvm_class *head;
    if (c->gc_dirty || mg_atomic_cas(&c->gc_dirty, 0, 1) != 0) return;
    do {
        head = g_dirty_classes;
        c->gc_dirty_next = head;
    } while (mg_atomic_cas_ptr((void *volatile *)(void *)&g_dirty_classes, head, c) != head);
}

/* The list taken whole, and its classes' marks cleared (`fn` given each first, as it is taken). */
static u32 dirty_classes_take(void (*fn)(mg_dvm_class *c, void *user))
{
    mg_dvm_class *c, *next;
    u32 n = 0;
    do c = g_dirty_classes;
    while (mg_atomic_cas_ptr((void *volatile *)(void *)&g_dirty_classes, c, NULL) != c);
    for (; c; c = next) {
        next = c->gc_dirty_next;
        if (fn) fn(c, NULL);
        c->gc_dirty_next = NULL;
        mg_atomic_xchg(&c->gc_dirty, 0);
        n++;
    }
    return n;
}

/*
 * A static reference store. The thread keeps the class in it (gc_class) around the store, as the heap's barrier keeps the
 * slot: stopped between the store and the class's note, the class is read again at the second stop all the same. Noted
 * after the store, so that a class read again before it is noted again. A thread the runtime does not know notes it before
 * and after.
 */
void mg_dvm_static_ref_store(mg_dvm_thread *t, mg_dvm_class *c, mg_jobj **slot, mg_jobj *value)
{
    if (!t) t = mg_dvm_self_existing();
    if (!t) {
        if (g_barrier_active) class_dirty(c);
        *(mg_jobj *volatile *)slot = value;
        if (g_barrier_active) class_dirty(c);
        return;
    }
    t->gc_class = c;
    *(mg_jobj *volatile *)slot = value;
    if (g_barrier_active) class_dirty(c);
    t->gc_class = NULL;
}

void mg_dvm_gc_class_changed(mg_dvm_class *c)
{
    if (g_barrier_active) class_dirty(c);
}

/* At the second stop: the class of the static store each thread was stopped in, read again. */
static void class_stopped_in(mg_dvm_thread *t, void *user)
{
    mg_dvm_class *c = t->gc_class;
    (void)user;
    if (c) class_roots(c, NULL);
}

static void slot_forgotten(mg_dvm_thread *t, void *user)
{
    (void)user;
    t->gc_slot = NULL;
}

/* At the second stop: the object of each store a thread was stopped in noted. */
static void slot_noted(mg_dvm_thread *t, void *user)
{
    void *slot = t->gc_slot;
    (void)user;
    if (slot) mg_dvm_heap_note_pending(slot);
    t->gc_slot = NULL;
}

/* Rounds of following what the app changed while it marked, before the second stop, so that stop has less to follow. */
#define PRECLEAN_ROUNDS 3
#define PRECLEAN_ENOUGH 1024

/*
 * The classes' statics and the interned strings, read alongside the app instead of at the first stop (7.6 ms of its 13 on a
 * KVADRA_T, package 17), and followed. What changes meanwhile is still found: the second stop reads again the statics of
 * each class the barrier noted (mg_dvm_static_ref_store; every class's where the write watch finds the changes instead), a
 * string interned meanwhile is marked as it is put in, and where the strings' table grew meanwhile (its strings moved, some
 * to slots already read) the second stop reads the table again (returned: its slots when read). A class linked meanwhile
 * is noted as it is published. Each part is read under the runtime's lock, which links classes and grows the table.
 */
static u32 classes_alongside(u32 *followed)
{
    u32 slots, p, parts;
    g_root_next = 0;
    g_root_buckets = 64;
    g_root_slots = 512;
    mg_dvm_lock();
    slots = mg_dvm_interned_slots();
    g_root_class_parts = (mg_dvm_class_buckets() + g_root_buckets - 1) / g_root_buckets;
    g_root_string_parts = (slots + g_root_slots - 1) / g_root_slots;
    mg_dvm_unlock();
    if (g_nhelpers) {
        g_roots_locked = true;
        shared(roots_round);
        g_roots_locked = false;
    } else {
        parts = g_root_class_parts + g_root_string_parts;
        for (p = 0; p < parts; p++) {
            mg_dvm_lock();
            if (p < g_root_class_parts)
                mg_dvm_each_linked_part(p * g_root_buckets, (p + 1) * g_root_buckets, class_roots, NULL);
            else
                mg_dvm_interned_part((p - g_root_class_parts) * g_root_slots, (p - g_root_class_parts + 1) * g_root_slots,
                                     string_root, NULL);
            mg_dvm_unlock();
            while (G.main.n) {
                follow(&G.main, G.main.stack[--G.main.n]);
                marker_priority_now(*followed);
            }
        }
    }
    g_root_buckets = ROOT_BUCKETS;
    g_root_slots = ROOT_SLOTS;
    return slots;
}

/*
 * A test's check of the classes the barrier noted (MEGLER_GC_VERIFY_STATICS=1): after the second stop has marked, every
 * class's statics, Class object and error read again, and an object of the heap among them left unmarked -- a store the
 * barrier missed -- said, and marked (the caller follows it).
 */
static int g_verify_statics = -1;
static u32 g_statics_missed;

static void static_verified(mg_dvm_class *c, mg_jobj *o)
{
    if (!o || mg_dvm_heap_find((mg_addr)o) != o || mg_dvm_heap_is_marked(o)) return;
    if (g_statics_missed++ < 8) mg_warn("gc: statics missed: %s holds %p, not marked", c->name, (void *)o);
    reach(&G.main, o);
}

static void class_verified(mg_dvm_class *c, void *user)
{
    int i;
    (void)user;
    static_verified(c, c->mirror);
    static_verified(c, c->init_error);
    if (!c->statics) return;
    for (i = 0; i < c->nsrefs; i++) static_verified(c, c->statics[i].l);
}

static void statics_verify(void)
{
    if (g_verify_statics < 0) {
        const char *on = getenv("MEGLER_GC_VERIFY_STATICS");
        g_verify_statics = on && on[0] == '1';
    }
    if (!g_verify_statics) return;
    g_statics_missed = 0;
    mg_dvm_each_linked_locked(class_verified, NULL);
    mg_info("gc: statics verified: %u missed", (unsigned)g_statics_missed);
    drain();
    while (G.overflow) heap_rescan_marked();
}

/*
 * A test's check of the large objects the barrier noted (MEGLER_GC_VERIFY_LARGE=1): after the second stop has marked, the
 * references of every marked large object read again, and an object of the heap among them left unmarked -- a store the
 * barrier missed -- said, and marked (and followed).
 */
static int g_verify_large = -1;
static u32 g_large_missed;

static void large_child_verified(mg_dvm_obj *holder, mg_jobj *o)
{
    if (!o || mg_dvm_heap_find((mg_addr)o) != o || mg_dvm_heap_is_marked(o)) return;
    if (g_large_missed++ < 8)
        mg_warn("gc: large missed: a %s at %p holds %p, not marked", holder->cls ? holder->cls->name : "?", (void *)holder, (void *)o);
    reach(&G.main, o);
}

static void large_verified(void *p)
{
    mg_dvm_obj *o = (mg_dvm_obj *)p;
    mg_jobj *j = &o->j;
    u32 i;
    if (j->kind == MG_J_OBJ_ARRAY) {
        if (j->u.oarr.v)
            for (i = 0; i < j->u.oarr.len; i++) large_child_verified(o, j->u.oarr.v[i]);
    } else if (j->kind != MG_J_PRIM_ARRAY && j->kind != MG_J_STRING && o->cls && o->cls->ref_slots_ready) {
        mg_jvalue *slots = mg_dvm_slots(j);
        bool reference = o->cls->gc_ref && g_referent >= 0;
        for (i = 0; i < o->cls->nref_slots; i++)
            if (!reference || o->cls->ref_slots[i] != (u32)g_referent) large_child_verified(o, slots[o->cls->ref_slots[i]].l);
    }
}

static void large_verify(void)
{
    if (g_verify_large < 0) {
        const char *on = getenv("MEGLER_GC_VERIFY_LARGE");
        g_verify_large = on && on[0] == '1';
    }
    if (!g_verify_large) return;
    g_large_missed = 0;
    mg_dvm_heap_each_marked_large(large_verified);
    mg_info("gc: large verified: %u missed", (unsigned)g_large_missed);
    drain();
    while (G.overflow) heap_rescan_marked();
}

static bool collect_alongside(void)
{
    /* (tw the write watch started again, tm the marks cleared, tp the written pages' objects followed, td what they reach, tq the references.) */
    u64 t0, t1, t2, t3, t4, t5, t7, tw, tm = 0, tp = 0, td = 0, tq = 0;
    u64 faults0, faults1 = 0, faults2 = 0, faults3 = 0;   /* the process's page faults at each stop's start and end */
    u64 first_stop_begin, stop_begin, heap_unlocked = 0;
    u64 first_to_stop = 0, second_to_stop = 0, first_resume = 0, second_resume = 0;
    /* (t8 the sweep alongside the app done, t9 the heap unlocked after it; locked_ns the heap's lock held after the second stop.) */
    u64 t8 = 0, t9, locked_ns;
    u32 objects, written = 0, pending = 0, released = 0, since0 = 0, native0 = 0, followed = 0, decommitted = 0;
    u32 precleaned = 0, preclean_rounds = 0, fresh_objects = 0, string_slots = 0;
    u64 preclean_ns = 0, classes_alongside_ns = 0, tc0;
    u64 held = 0, black = 0, traced = 0;
    char makers[200], large[600], classes[900];
    bool ok, hurried, barrier_was = false, swept_alongside = false;
    mg_dvm_gc_result r;
    mg_dvm_heap_info hi;
    roots_took first, second;
    memset(&r, 0, sizeof(r));
    memset(&hi, 0, sizeof(hi));
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    makers[0] = large[0] = classes[0] = 0;
    mg_lock_acquire(&g_gc_lock);
    helpers_start();
    t_collecting = true;
    g_collector = NULL;
    g_counting = false;
    /* Behind from the start where the last one was found behind (g_hurry). */
    mg_atomic_xchg(&g_hurry, mg_atomic_xchg(&g_hurry_asked, 0) ? 1 : 0);
    /* The arenas' write watch started again before the first stop, the app running (mg_dvm_heap_watch_restart). */
    tw = mg_time_monotonic_ns();
    mg_dvm_heap_watch_restart();
    /* The first stop. */
    t0 = mg_time_monotonic_ns();
    tw = t0 - tw;
    faults0 = mg_mem_page_faults();
    locks_take();
    objects = mg_dvm_heap_objects();
    /* (References made alongside are found when their page is looked at again: room for them too.) */
    marking_ready(objects, 2 * references_now());
    /* (Alongside the app soft references are never cleared: that is the collection before an OutOfMemoryError's, a stopped one.) */
    G.soft_kept = true;
    g_busy = 1;
    first_stop_begin = stop_begin = mg_time_monotonic_ns();
    g_skip_unchanged_frames = false;
    stop_threads_for_gc();
    t1 = mg_time_monotonic_ns();
    ok = !g_stop_failed;
    if (ok) {
        remember_safe_frames();
        say_makers(makers, sizeof(makers));
        tm = mg_time_monotonic_ns();
        mg_dvm_heap_clear_marks();
        mg_dvm_heap_clear_pending();
        tm = mg_time_monotonic_ns() - tm;
        mg_dvm_heap_alloc_black(true);
        mg_dvm_threads_each(slot_forgotten, NULL);
        /* (Classes noted by an earlier collection's barrier after its second stop took the list, or one that gave up.) */
        dirty_classes_take(NULL);
        mg_atomic_xchg(&g_barrier_active, !mg_dvm_heap_watched());
        /* (What was made before it: what was made while it marks is the difference at its end.) */
        since0 = (u32)g_since;
        native0 = (u32)g_native_since;
        roots_pushed(&first, ROOTS_NO_CLASSES, false);
    }
    faults1 = mg_mem_page_faults();
    resume_threads();
    g_busy = 0;
    t2 = mg_time_monotonic_ns();
    first_to_stop = g_to_stop_ns;
    first_resume = g_resume_ns;
    locks_give(true);
    heap_unlocked = mg_time_monotonic_ns();
    slow_stop_said();
    pause_interval("alongside-first", t0, stop_begin, t1, t2, heap_unlocked, ok);
    if (!ok) {
        t_collecting = false;
        mg_lock_release(&g_gc_lock);
        stop_failed_said("alongside");
        return false;
    }
    /* Alongside the app: the collection's own thread below the app's threads meanwhile, as its helpers (marker_priority), unless
       the machine is near the end of its memory, or the collection behind. */
    g_pressed = memory_pressed();
    g_alongside = true;
    if (t_cycle) marker_priority();
    tc0 = mg_time_monotonic_ns();
    string_slots = classes_alongside(&followed);
    classes_alongside_ns = mg_time_monotonic_ns() - tc0;
    if (g_nhelpers && G.main.n >= PARALLEL_MIN) drain_shared();
    while (G.main.n) {
        follow(&G.main, G.main.stack[--G.main.n]);
        marker_priority_now(followed);
    }
    /* What the app changed meanwhile, followed while it still runs (only the barrier's notes; the write watch has none). */
    if (g_barrier_active) {
        u64 tc = mg_time_monotonic_ns();
        u32 n;
        do {
            n = mg_dvm_heap_preclean(follow_pending, &G.main);
            precleaned += n;
            preclean_rounds++;
            if (g_nhelpers && G.main.n >= PARALLEL_MIN) drain_shared();
            while (G.main.n) {
                follow(&G.main, G.main.stack[--G.main.n]);
                marker_priority_now(followed);
            }
        } while (n >= PRECLEAN_ENOUGH && preclean_rounds < PRECLEAN_ROUNDS);
        preclean_ns = mg_time_monotonic_ns() - tc;
    }
    g_alongside = false;
    hurried = g_hurry != 0;
    if (t_cycle) marker_priority();
    t3 = mg_time_monotonic_ns();
    /* The second stop. */
    locks_take();
    t4 = mg_time_monotonic_ns();
    g_busy = 1;
    faults2 = mg_mem_page_faults();
    stop_begin = mg_time_monotonic_ns();
    g_skip_unchanged_frames = true;
    stop_threads_for_gc();
    g_skip_unchanged_frames = false;
    t5 = mg_time_monotonic_ns();
    /* (With the barrier, its notes say which classes changed; with the write watch, every class's statics are read again.) */
    barrier_was = mg_atomic_xchg(&g_barrier_active, 0) != 0;
    ok = !g_stop_failed;
    if (ok) {
        roots_pushed(&second, barrier_was ? ROOTS_DIRTY_CLASSES : ROOTS_ALL_CLASSES, mg_dvm_interned_slots() != string_slots);
        tp = mg_time_monotonic_ns();
        if (mg_dvm_heap_watched() && g_nhelpers) {
            /* The marked large objects and the objects with fields by name on this thread, into the pool; the arenas shared. */
            mg_dvm_heap_each_marked_large(follow_main);
            follow_with_fields();
            g_written_arenas = mg_dvm_heap_arenas();
            g_written_next = 0;
            g_written_pages = 0;
            shared(written_round);
            written = (u32)g_written_pages;
        } else if (!mg_dvm_heap_watched() && g_nhelpers) {
            /* The barrier's notes: the objects with fields by name and those of stopped stores on this thread, into the pool; the parts shared. */
            follow_with_fields();
            mg_dvm_threads_each(slot_noted, NULL);
            g_written_arenas = mg_dvm_heap_arenas();
            g_changed_next = 0;
            g_changed_count = 0;
            g_changed_fresh = 0;
            shared(pending_round);
            pending = (u32)g_changed_count;
            fresh_objects = (u32)g_changed_fresh;
        } else {
            /*
             * The write watch has no notes: what it found written, and every marked large object. The barrier notes a large
             * object as it does a small one (mg_dvm_heap_note_pending): only those noted are followed again, with the
             * others pending, not every marked one.
             */
            if (mg_dvm_heap_watched()) written = mg_dvm_heap_each_written(follow_main);
            follow_with_fields();
            mg_dvm_threads_each(slot_noted, NULL);
            pending = mg_dvm_heap_each_pending(follow_pending, &G.main, &fresh_objects);
        }
        td = mg_time_monotonic_ns();
        tp = td - tp;
        drain();
        while (G.overflow) heap_rescan_marked();
        if (barrier_was) {
            statics_verify();
            large_verify();
        }
        tq = mg_time_monotonic_ns();
        td = tq - td;
        if (g_referent >= 0) process_references();
        tq = mg_time_monotonic_ns() - tq;
    }
    faults3 = mg_mem_page_faults();
    resume_threads();
    t7 = mg_time_monotonic_ns();
    second_to_stop = g_to_stop_ns;
    second_resume = g_resume_ns;
    locks_give(false);
    /* The heap still locked: nothing is being made, and what is made from now on is made unmarked. */
    mg_dvm_heap_alloc_black(false);
    if (ok) {
        /*
         * What lives is what the heap holds after the sweep less what was made while it marked: that was made marked and kept,
         * not traced (budget_set). And that, made since the first stop, counts toward the next collection: g_since less what
         * it was then -- before the heap is unlocked, so that what the app makes while the sweep goes on beside it is not taken
         * for the next one's due (mg_dvm_gc).
         */
        held = mg_dvm_live_bytes();
        black = mg_dvm_heap_black_made();
        mg_atomic_add(&g_since, -(i32)since0);
        mg_atomic_add(&g_native_since, -(i32)native0);
        /* The sweep alongside the app, the heap locked at its start and end only (mg_dvm_heap_sweep_begin). */
        swept_alongside = mg_dvm_heap_sweep_begin(mg_dvm_object_dying, g_poison, &r.freed_objects, &r.freed_bytes);
        if (swept_alongside) {
            mg_dvm_heap_unlock();
            heap_unlocked = mg_time_monotonic_ns();
            g_busy = 0;
            r.sweepers = mg_dvm_heap_sweep_alongside(&r.freed_objects, &r.freed_bytes);
            t8 = mg_time_monotonic_ns();
            mg_dvm_heap_lock();
            mg_dvm_heap_sweep_end();
        } else {
            r.sweepers = mg_dvm_heap_sweep(mg_dvm_object_dying, g_poison, &r.freed_objects, &r.freed_bytes);
        }
        held = held > r.freed_bytes ? held - r.freed_bytes : 0;
        traced = held > black ? held - black : 0;
        released = budget_set(traced);
        t9 = mg_time_monotonic_ns();
        if (t9 - g_large_said_ns > 30000000000ull && mg_dvm_heap_large_report(large, sizeof(large), 6)) g_large_said_ns = t9;
        classes_report(classes, sizeof(classes), t9, traced);
    }
    mg_dvm_heap_unlock();
    t9 = mg_time_monotonic_ns();
    if (swept_alongside) {
        r.sweep_ns = t9 - t7;
        locked_ns = (heap_unlocked - t7) + (t9 - t8);
        decommitted = mg_dvm_heap_spare_decommit();
    } else {
        heap_unlocked = t9;
        g_busy = 0;
        locked_ns = t9 - t7;
        if (ok) r.sweep_ns = locked_ns;
    }
    slow_stop_said();
    pause_interval("alongside-second", t3, stop_begin, t5, t7, heap_unlocked, ok);
    if (ok && !mg_dvm_heap_watched())
        mg_info("gc barrier: request_ns=%llu first_stop_ms=%.3f second_stop_ms=%.3f post_resume_heap_ms=%.3f pending_objects=%u "
                "fresh_objects=%u precleaned_objects=%u preclean_rounds=%u preclean_ms=%.3f classes_alongside_ms=%.3f dirty_classes=%u "
                "marked_alongside_ms=%.3f sweep_alongside_ms=%.3f sweep_end_locked_ms=%.3f decommitted_blocks=%u "
                "first_to_stop_ms=%.3f second_to_stop_ms=%.3f first_resume_ms=%.3f second_resume_ms=%.3f threads_stopped=%u "
                "threads_held=%u dvm_stacks_skipped=%u",
                (unsigned long long)t0, (double)(t2 - first_stop_begin) / 1e6, (double)(t7 - stop_begin) / 1e6,
                (double)(heap_unlocked - t7) / 1e6, (unsigned)pending, (unsigned)fresh_objects, (unsigned)precleaned,
                (unsigned)preclean_rounds, (double)preclean_ns / 1e6, (double)classes_alongside_ns / 1e6,
                (unsigned)second.dirty_classes, (double)(t3 - t2) / 1e6, swept_alongside ? (double)(t8 - heap_unlocked) / 1e6 : 0.0,
                swept_alongside ? (double)(t9 - t8) / 1e6 : 0.0, (unsigned)decommitted, (double)first_to_stop / 1e6,
                (double)second_to_stop / 1e6, (double)first_resume / 1e6, (double)second_resume / 1e6, (unsigned)g_nstopped,
                (unsigned)g_nheld, (unsigned)g_dvm_stacks_skipped);
    if (!ok) {
        /* Given up: the marks mean nothing now; the next collection clears them. */
        stop_failed_said("alongside, at the second stop");
    }
    if (large[0]) mg_info("gc: the large objects (over 2 KB each) by class: %s", large);
    if (classes[0]) mg_info("gc: the live objects by class: %s", classes);
    if (ok) {
        mg_atomic_add(&g_collections, 1);
        g_pause_ns += (t2 - t0) + (t7 - t4) + locked_ns;
        mg_dvm_heap_stats(&hi);
        /* (What each stop's time went to, part by part: the stops of Spotify's on a Lumia 650 were 85 to 180 ms, package 664.) */
        mg_info("gc: alongside the app: stopped %.1f ms and %.1f ms (to stop %.1f and %.1f; at the first the marks %.1f, the classes and "
                "strings %.1f, the other exact roots %.1f -- the JNI layer's %.1f --, the stacks %.1f; at the second the classes and strings "
                "%.1f, the other exact roots %.1f -- the JNI layer's %.1f --, the stacks %.1f, %u written pages' objects + %u changed objects %.1f, what they reach "
                "%.1f, the references %.1f; page faults %u and %u); the write watch started again before in %.1f; marked alongside in %.1f ms "
                "by %u threads%s; sweep %.1f by %u%s, the heap locked %.1f of it; freed %.1f MB (%u objects), live %.1f MB as traced, the heap %.1f MB with %.1f MB made "
                "while it marked (%u objects in all); the budget %.1f MB; the heap's blocks %u MB in %u arenas, %u given back; the mark "
                "stack's most %u of %u%s; %u threads stopped (%u held where they waited)%s%s",
                (double)(t2 - t0) / 1e6, (double)(t7 - t4) / 1e6, (double)(t1 - t0) / 1e6, (double)(t5 - t4) / 1e6, (double)tm / 1e6,
                (double)first.classes_ns / 1e6, (double)first.exact_ns / 1e6, (double)first.jni_ns / 1e6, (double)first.stacks_ns / 1e6,
                (double)second.classes_ns / 1e6, (double)second.exact_ns / 1e6, (double)second.jni_ns / 1e6, (double)second.stacks_ns / 1e6,
                (unsigned)written, (unsigned)pending, (double)tp / 1e6, (double)td / 1e6, (double)tq / 1e6, (unsigned)(faults1 - faults0),
                (unsigned)(faults3 - faults2), (double)tw / 1e6, (double)(t3 - t2) / 1e6, (unsigned)G.markers,
                hurried ? ", behind and hurried" : "", (double)r.sweep_ns / 1e6, (unsigned)r.sweepers,
                swept_alongside ? " alongside the app" : "", (double)locked_ns / 1e6, (double)r.freed_bytes / 1048576.0,
                (unsigned)r.freed_objects, (double)traced / 1048576.0, (double)held / 1048576.0, (double)black / 1048576.0,
                (unsigned)mg_dvm_heap_objects(), (double)g_budget / 1048576.0, (unsigned)(hi.reserved >> 20), (unsigned)hi.arenas,
                (unsigned)released, (unsigned)G.peak, (unsigned)G.main.cap, G.rescans ? ", overflowed" : "", (unsigned)g_nstopped,
                (unsigned)g_nheld, makers[0] ? "; made since the last by " : "", makers);
    }
    t_collecting = false;
    if (ok) {
        /* The addresses as the sweep left them, and the budget no more than they allow. */
        addresses_measured();
        if (budget_after(g_live) < g_budget) g_budget = budget_after(g_live);
    }
    mg_lock_release(&g_gc_lock);
    if (ok && (g_pending_refs || g_nto_finalize)) reference_work();
    return ok;
}

static MG_HOSTCB void cycle_main(void *arg)
{
    (void)arg;
    t_cycle = true;
    for (;;) {
        bool ok;
        mg_lock_acquire(&g_cycle_lock);
        while (!g_cycle_asked) mg_cond_wait(&g_cycle_wake, &g_cycle_lock);
        g_cycle_asked = false;
        g_cycle_running = true;
        mg_lock_release(&g_cycle_lock);
        ok = collect_alongside();
        mg_lock_acquire(&g_cycle_lock);
        g_cycle_running = false;
        g_cycles++;
        if (g_explicit_cycle) {
            g_explicit_cycle->ok = ok;
            g_explicit_cycle->done = true;
            g_explicit_cycle = NULL;
        }
        mg_cond_broadcast(&g_cycle_done);
        mg_lock_release(&g_cycle_lock);
    }
}

/* The cycle lock is held while a request and its waiter are registered. */
static bool cycle_ask_locked(void)
{
    bool asked = true;
    if (!g_cycle_thread) {
        mg_thread *t = mg_thread_start(cycle_main, NULL, (size_t)128 << 10, "gc");
        if (t) {
            marker_thread_known(t);
            mg_thread_detach(t);
            g_cycle_thread = true;
        }
    }
    if (!g_cycle_thread) asked = false;
    else if (!g_cycle_running && !g_cycle_asked) {
        g_cycle_asked = true;
        mg_cond_signal(&g_cycle_wake);
    }
    return asked;
}

/* A collection alongside the app asked for, its thread started the first time; false when there is no such thread. */
static bool cycle_ask(void)
{
    bool asked;
    mg_lock_acquire(&g_cycle_lock);
    asked = cycle_ask_locked();
    mg_lock_release(&g_cycle_lock);
    return asked;
}

static bool cycle_busy(void) { return g_cycle_running || g_cycle_asked; }

/* The app's main thread, which waits for a collection alongside the app a budget later than the others (mg_dvm_gc). */
void mg_dvm_gc_main_thread(void) { t_main = true; }

void mg_dvm_gc_alongside_wait(void)
{
    /* (A thread holding the runtime's lock does not wait: the collection's stops take that lock.) */
    if (mg_dvm_lock_mine() || t_collecting) return;
    mg_lock_acquire(&g_cycle_lock);
    while (g_cycle_running || g_cycle_asked) mg_cond_wait(&g_cycle_done, &g_cycle_lock);
    mg_lock_release(&g_cycle_lock);
}

u64 mg_dvm_gc_alongside_cycles(void)
{
    u64 cycles;
    mg_lock_acquire(&g_cycle_lock);
    cycles = g_cycles;
    mg_lock_release(&g_cycle_lock);
    return cycles;
}

/*
 * The reference thread: a thread of the runtime's own, attached to Java as a daemon, that does what Java code must do after a
 * collection and the collector itself may not (it stops every thread, and runs on whichever one allocated): it hands the
 * cleared references to ReferenceQueue.enqueuePending (libcore's, which runs a Cleaner and enqueues the rest), and calls
 * finalize() on the objects found to finalize, catching what each throws. An object stays a root while it waits; after its
 * finalize() the next collection frees it, unless it made itself reachable again.
 */
static MG_HOSTCB void reference_main(void *arg)
{
    mg_jvalue v;
    (void)arg;
    mg_dvm_self();
    mg_dvm_thread_attach("HeapTaskDaemon", NULL, true);
    mg_info("gc: reference thread tid=%u", (unsigned)mg_thread_self_id());
    for (;;) {
        mg_jobj *list, *o = NULL;
        mg_lock_acquire(&g_final_lock);
        while (!g_pending_refs && !g_nto_finalize) mg_cond_wait(&g_final_cond, &g_final_lock);
        list = g_pending_refs;
        g_pending_refs = NULL;
        if (!list && g_nto_finalize) {
            o = g_to_finalize[--g_nto_finalize];
            mg_atomic_add(&g_finalizing, 1);
        }
        mg_lock_release(&g_final_lock);
        if (list) {
            v.j = 0;
            v.l = list;
            if (!mg_dvm_call_static("java/lang/ref/ReferenceQueue", "enqueuePending", "(Ljava/lang/ref/Reference;)V", &v, NULL)) mg_dvm_clear_pending();
        }
        if (o) {
            if (!mg_dvm_call_virtual(o, "finalize", "()V", NULL, NULL)) mg_dvm_clear_pending();
            o = NULL;
            mg_lock_acquire(&g_final_lock);
            mg_atomic_add(&g_finalizing, -1);
            mg_cond_broadcast(&g_final_cond);
            mg_lock_release(&g_final_lock);
        }
    }
}

static void reference_work(void)
{
    mg_lock_acquire(&g_final_lock);
    if (!g_ref_thread) {
        g_ref_thread = mg_thread_start(reference_main, NULL, 1u << 20, "references");
        if (g_ref_thread) mg_thread_detach(g_ref_thread);
    }
    mg_cond_broadcast(&g_final_cond);
    mg_lock_release(&g_final_lock);
}

void mg_dvm_gc_run_finalization(void)
{
    u64 until = mg_time_monotonic_ns() + 10000000000ull;
    mg_lock_acquire(&g_final_lock);
    while ((g_nto_finalize || g_finalizing) && mg_time_monotonic_ns() < until) mg_cond_wait_ns(&g_final_cond, &g_final_lock, 100000000ull);
    mg_lock_release(&g_final_lock);
}

/* A collection alongside the app is behind: its markers take their usual priority (g_hurry), and the next starts so. */
static void hurry(void)
{
    if (!g_hurry_asked) mg_atomic_xchg(&g_hurry_asked, 1);
    if (!g_hurry && !mg_atomic_xchg(&g_hurry, 1)) {
        /* Its markers' priority raised from here, at once (see g_marker_threads). */
        i32 i, n = g_nmarker_threads;
        mg_atomic_add(&g_raised, 1);
        for (i = 0; i < n; i++) mg_thread_set_priority(g_marker_threads[i], 0);
    }
}

bool mg_dvm_gc(const char *reason, mg_dvm_gc_result *out)
{
    mg_dvm_gc_result r;
    bool ok;
    /*
     * One due to allocation marks alongside the app, unless the process is short of addresses (addresses_short): then it
     * stops the app while it marks, and nothing made meanwhile is kept.
     */
    if (!out && !strcmp(reason, "allocation") && alongside_on() && !addresses_short() && cycle_ask()) {
        /*
         * Asked for, and the app goes on. One that has made two budgets' worth since the last collection -- one beyond what
         * this one was asked at -- waits for it to end, so that the heap does not grow without end while it marks: the heap
         * then holds what lives and two budgets, a budget being half of what lives (budget_after). It was three budgets
         * beyond, of budgets that counted what was made while each collection marked as living: WhatsApp's heap grew to
         * 565 MB of blocks for some 95 MB that lived (HP Elite x3, 0.1.0.671). Where memory is pressed, one budget's worth,
         * which is what the collection was asked at: a thread that makes anything more waits. Half a budget beyond it, or
         * any thread waiting, the collection is behind: its markers no longer give way to the app (hurry).
         *
         * The app's main thread one budget's worth later than the others. It waited with them: Spotify on a Lumia 650 was
         * pressed at every collection, one each 3 to 5 s while its lists moved, and its main thread stood in each until the
         * collection ended -- the marking alongside, the second stop and the sweep, 0.5 to 0.7 s -- a fifth of its time in
         * all, the frames and the touches waiting meanwhile (package 664). It makes 1 to 2 MB in such a time; the other
         * threads, Google Play services' among them (a third of what was made), still wait.
         */
        u64 times = memory_pressed() ? 1 : 2, made = (u64)(u32)g_since;
        if (t_main) times++;
        if (made > g_budget + g_budget / 2 || made > times * g_budget) hurry();
        if (made > times * g_budget) mg_dvm_gc_alongside_wait();
        return true;
    }
    if (!out && !strcmp(reason, "System.gc") && g_dvm.running && alongside_on() && !addresses_short() &&
        !mg_dvm_lock_mine() && !t_collecting) {
        explicit_cycle request = { false, false };
        bool asked;
        mg_lock_acquire(&g_cycle_lock);
        while (g_cycle_running || g_cycle_asked) mg_cond_wait(&g_cycle_done, &g_cycle_lock);
        asked = cycle_ask_locked();
        if (asked) {
            g_explicit_cycle = &request;
            while (!request.done) mg_cond_wait(&g_cycle_done, &g_cycle_lock);
        }
        mg_lock_release(&g_cycle_lock);
        if (asked) {
            if (request.ok) mg_info("gc: explicit collection completed alongside");
            else mg_warn("gc: explicit collection alongside failed");
            return request.ok;
        }
    }
    mg_dvm_gc_alongside_wait();
    ok = collect(reason, true, &r);
    if (out) *out = r;
    if (!ok) {
        mg_warn("gc: %s: not collected: %s", reason, r.not_collected[0] ? r.not_collected : "a thread of the runtime's could not be stopped");
        return false;
    }
    if (!r.objects) return true;
    {
        char roots[200];
        if (r.roots_shared)
            snprintf(roots, sizeof(roots), "the exact roots %.1f -- %u of the JNI layer's %.1f --, then %u classes and %u interned strings and what they hold %.1f",
                     (double)r.roots_ns / 1e6, (unsigned)r.jni_roots, (double)r.jni_ns / 1e6, (unsigned)r.classes, (unsigned)r.strings,
                     (double)r.classes_ns / 1e6);
        else
            snprintf(roots, sizeof(roots), "the exact roots %.1f -- %u classes %.1f, %u interned strings %.1f, %u of the JNI layer's %.1f --",
                     (double)r.roots_ns / 1e6, (unsigned)r.classes, (double)r.classes_ns / 1e6, (unsigned)r.strings, (double)r.strings_ns / 1e6,
                     (unsigned)r.jni_roots, (double)r.jni_ns / 1e6);
    {
        mg_dvm_heap_info hi;
        mg_dvm_heap_stats(&hi);
        mg_info("gc: %s: %.1f ms (stop %.1f, mark %.1f by %u threads: %s, the stacks %.1f, the rest following references; sweep %.1f by %u); freed "
                "%.1f MB (%u objects), live %.1f MB (%u objects); the budget %.1f MB; the heap's blocks %u MB in %u arenas, %u given back; the "
                "mark stack's most %u of %u%s; %u threads stopped (%u held where they waited); %.2f MB (%u objects) found only through a conservative root%s%s",
                reason, (double)(r.stop_ns + r.mark_ns + r.sweep_ns) / 1e6, (double)r.stop_ns / 1e6, (double)r.mark_ns / 1e6, (unsigned)r.markers,
                roots, (double)r.stacks_ns / 1e6, (double)r.sweep_ns / 1e6, (unsigned)r.sweepers,
                (double)r.freed_bytes / 1048576.0, (unsigned)r.freed_objects, (double)r.live_bytes / 1048576.0, (unsigned)r.live_objects,
                (double)g_budget / 1048576.0, (unsigned)(hi.reserved >> 20), (unsigned)hi.arenas, (unsigned)r.arenas_released,
                (unsigned)r.mark_peak, (unsigned)r.mark_room, r.mark_overflowed ? ", overflowed" : "", (unsigned)r.threads_stopped,
                (unsigned)r.threads_held, (double)r.conservative_bytes / 1048576.0, (unsigned)r.conservative, r.makers[0] ? "; made since the last by " : "", r.makers);
        mg_info("gc pause: mode=stw duration=%.3f ms stop=%.3f ms mark=%.3f ms heap-lock-sweep=%.3f ms markers=%u",
                (double)(r.stop_ns + r.mark_ns) / 1e6, (double)r.stop_ns / 1e6,
                (double)r.mark_ns / 1e6, (double)r.sweep_ns / 1e6, (unsigned)r.markers);
    }
    }
    return true;
}

bool mg_dvm_gc_marked(const mg_jobj *o)
{
    bool marked;
    mg_dvm_heap_lock();
    marked = o && mg_dvm_heap_find((mg_addr)o) == (const void *)o && mg_dvm_heap_is_marked(o);
    mg_dvm_heap_unlock();
    return marked;
}
