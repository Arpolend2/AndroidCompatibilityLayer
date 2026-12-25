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
 * Between the stop and the resume nothing is allocated, freed, formatted or logged, no thread is made, and no lock is taken
 * but the collector's own and those the collection took before the stop: a stopped thread may hold the C library's heap
 * lock, the log's, or Windows' loader lock. The mark stack is the collector's own, kept from one collection to the next
 * and grown before a stop to as many entries as the heap has objects, where that can be had ("the collector's own
 * memory"); should it run out all the same, the overflow is finished by going over the heap for marked objects instead of
 * allocating. The mark is shared with helper threads of the collector's own once there is enough of it ("marking in
 * parallel"), which a stop never waits for; and a stop in which nothing moves is given up, the threads let go by a watch
 * ("the stop's watch").
 */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

#include "../artvm/mg_artvm.h"
#include "mg_dvm_internal.h"
#include "../mg_core.h"

/* ------------------------------------------------------------ the C roots */

/* (A Java app's GL threads take 32, the window's layers 8, native code's windows of SurfaceViews 48: 64 was not enough.) */
#define MAX_ROOTS 256
static mg_jobj **g_roots[MAX_ROOTS];
static volatile i32 g_nroots;

void mg_dvm_add_root(mg_jobj **slot)
{
    MG_ART_ROUTE_VOID(mg_artvm_add_root(slot));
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
        /*
         * Not moved by the compaction, and made where what never moves is (mg_dvm_heap_alloc_fixed): a java.lang.Thread,
         * which Thread.start hands to the new thread in memory of C's before that thread is one of the runtime's
         * (mg_dvm_art.c, started_thread), where no scan finds it; reflection's members, whose C state (`native`) pins
         * them anyway; class loaders, which the runtime keeps in tables of C's.
         */
        for (k = c; k && !c->gc_fixed; k = k->super)
            if (!strcmp(k->name, "java/lang/Thread") || !strcmp(k->name, "java/lang/reflect/AccessibleObject") || !strcmp(k->name, "java/lang/ClassLoader"))
                c->gc_fixed = true;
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
static mg_lock g_final_lock = MG_LOCK_NAMED("the finalizers' lock");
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
    volatile u32 beat;                 /* goes on while this thread reads roots and follows objects (the stop's watch) */
    /* The words it scans conservatively now: whose (mg_dvm_thread.id), what of the thread's (KEPT_*), from where (big_kept_note). */
    u8 src;
    u32 src_tid;
    mg_addr src_lo;
    /* The thread whose registers and C stacks it scans now, and what runs on it (LOOSE_*): what their words keep (loose_keeps). */
    const mg_dvm_thread *loose;
    u8 loose_mode;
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
 * Soft references keep their referents this collection (it is not the one before an OutOfMemoryError): a soft reference's
 * referent is then followed as it is marked, like a field, instead of after marking (process_references), which a
 * collection alongside the app does at its second stop, with every thread stopped while what soft references keep is
 * marked -- caches of pictures and parsed data. (X's second stops on a Lumia 930 spent 50 to 90 ms in "the references",
 * 0.1.0.758: how much of it this was, the next logs say.) A census follows none.
 */
/*
 * A stop, from before its first thread is stopped until its last is let go ("the stop's watch", below): open; then either
 * committed by the collecting thread, which from there on does what cannot be left half done (the references' clearing,
 * the resume), or given up by the watch, which has let the threads go. Given up, their stacks and the JNI layer's by-name
 * fields are the running threads' again and nothing of them is read (stop_lost), and what was marked means nothing.
 */
enum { WINDOW_NONE, WINDOW_OPEN, WINDOW_COMMITTED, WINDOW_GIVEN_UP };
static volatile i32 g_window;
static volatile i32 g_stop_moved;      /* goes on with each thread stopped and each step of a stop begun */
#define stop_lost() (g_window == WINDOW_GIVEN_UP)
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

/* An object reached: marked, and its references to follow later. `o` is an object's start, or anything else (ignored: nothing is read of it before the heap has said it is an object). True: it was not marked before. */
static bool reach(marker *k, void *o)
{
    k->beat++;
    if (!o || !(g_parallel || g_alongside ? mg_dvm_heap_set_mark_shared(o) : mg_dvm_heap_set_mark(o))) return false;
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
    return true;
}

/* A precise reference: an object of the runtime's, when the heap has it (one from before it started, or a C object, is not). */
static void reach_ref(mg_jobj *o, void *user)
{
    (void)user;
    reach(&G.main, o);
}

/*
 * The compaction's scan of the stacks and registers (compact_pins): a word that may point into an object pins that object's
 * block, if it is one being emptied, instead of marking it.
 */
static volatile bool g_pinning;
#define PIN_STACKS 1

/*
 * The large objects (BIG_KEPT_BYTES or more) a word of a thread's stacks or registers was the first to reach, the first
 * BIG_KEPT_MAX of a collection: whose word, where it was, for the log (big_kept_say). A conservative word keeps an object
 * that nothing else does, and a large array is a big target -- any word into it keeps it. Spotify's process kept the int[]
 * of Rive's ImageDecoder.decodeToBitmap, 251 MB of large objects (0.1.0.894), and no line said what held them.
 */
#define BIG_KEPT_BYTES (1u << 20)
#define BIG_KEPT_MAX 8
enum { KEPT_NONE, KEPT_FRAMES, KEPT_MARGIN, KEPT_SEGMENT, KEPT_C_STACK, KEPT_REGISTERS, KEPT_PARKED_REGS, KEPT_PARKED_STACK, KEPT_OUTER, KEPT_OWN };
static const char *const k_kept_where[] = {
    "", "its frames", "its frame stack above its frames", "a segment of its frames below the current one", "its C stack",
    "its registers", "the registers it parked with", "its C stack (parked in a wait)", "a C stack it went on from", "the collector's own stack"
};
typedef struct big_kept {
    const mg_dvm_class *c;
    u64 bytes;
    u32 tid, above;
    u32 into;                          /* the word's place in the object: 0 its start (a reference) */
    u8 where;
} big_kept;
static big_kept g_big_kept[BIG_KEPT_MAX];
static volatile i32 g_nbig_kept;
static volatile i32 g_loose_let_go;     /* loose words into large primitive arrays that kept none (loose_keeps) */

static void big_kept_note(const marker *k, void *o, mg_addr at, mg_addr w)
{
    i32 i = mg_atomic_add(&g_nbig_kept, 1) - 1;
    big_kept *b;
    if (i >= BIG_KEPT_MAX) return;
    b = &g_big_kept[i];
    b->c = MG_DVM_OBJ(o)->cls;
    b->bytes = MG_DVM_OBJ(o)->size;
    b->tid = k->src_tid;
    b->where = k->src;
    b->above = at && at >= k->src_lo ? (u32)(at - k->src_lo) : 0;
    b->into = (u32)(w - (mg_addr)o);
}

/*
 * The large objects a thread's word reached first in the last collection, said (at most once in 30 s, `now`): "[I 9.6 MB by
 * a word of "Rive CmdServer" (thread 7996): its frame stack above its frames, 48 bytes in". In a collection that stops the
 * app the exact roots and what they reach were marked before: the word alone keeps the object. In one alongside the app
 * every root is pushed before any is followed, and an object may be in a field too. Nothing when there were none.
 */
static u64 g_big_said_ns;
static void big_kept_say(u64 now)
{
    char line[1400], name[64];
    size_t at;
    i32 n = g_nbig_kept, i, loose = g_loose_let_go;
    if ((!n && !loose) || now - g_big_said_ns < 30000000000ull) return;
    g_big_said_ns = now;
    at = (size_t)snprintf(line, sizeof(line), "gc:");
    if (loose)
        at += (size_t)snprintf(line + at, sizeof(line) - at, " %d loose words of threads in native code or waits pointed into large primitive "
                               "arrays that are none of their references, pinned or local, and kept none%s", (int)loose, n ? ";" : "");
    if (n) at += (size_t)snprintf(line + at, sizeof(line) - at, " large objects a word of a thread's stack or registers reached first (%d in all):", (int)n);
    for (i = 0; i < n && i < BIG_KEPT_MAX && at + 200 < sizeof(line); i++) {
        const big_kept *b = &g_big_kept[i];
        if (!b->tid || !mg_dvm_thread_name_of(b->tid, name, sizeof(name))) mg_strlcpy(name, "?", sizeof(name));
        at += (size_t)snprintf(line + at, sizeof(line) - at, "%s %s %.1f MB by a word of \"%s\" (thread %u): %s", i ? ";" : "",
                               b->c && b->c->name ? b->c->name : "?", (double)b->bytes / 1048576.0, name, (unsigned)b->tid,
                               b->where < MG_COUNT(k_kept_where) ? k_kept_where[b->where] : "?");
        if (b->where != KEPT_REGISTERS && b->where != KEPT_PARKED_REGS)
            at += (size_t)snprintf(line + at, sizeof(line) - at, ", %u bytes in", (unsigned)b->above);
        if (b->into) at += (size_t)snprintf(line + at, sizeof(line) - at, ", pointing %u bytes into it", (unsigned)b->into);
        else at += (size_t)snprintf(line + at, sizeof(line) - at, ", pointing at its start");
    }
    mg_info("%s", line);
}

/*
 * Whether a loose word -- of a stopped thread's registers or C stacks (stopped_scanned), not of its frames -- keeps object o.
 * ART's collector is exact: nothing keeps an object but a reference to it. Here a word of a C stack keeps whatever it points
 * into, and a large array is a big target: in Spotify (0.1.0.897) the int[] of Rive's decodes, 9.6 MB each, were kept by
 * words that pointed into them from the C stacks of ExoPlayer's, OkHttp's and RxJava's threads parked in their waits or
 * blocked in a socket's read, and from the registers of Rive's own threads waiting for their next command: 209 MB of them,
 * until a new[] of Rive's found no room. Such a word is something native code or a wait left behind.
 *
 * So a word keeps a primitive array of LOOSE_KEPT_MIN bytes or more only where something could still use it as Android lets
 * it be used:
 *  - LOOSE_RUNTIME: the runtime's own code runs on the thread (bytecode, compiled code, a JNI function, the collector, the
 *    drawing...), which may hold a pointer into the elements while it copies them: kept, as before;
 *  - LOOSE_NATIVE: the thread is in native code (a native method, an attached thread's own code) or parked in a wait(): a
 *    word at the array's start is a reference and keeps it; a word inside it keeps it only when native code holds the
 *    elements (Get<Type>ArrayElements, GetPrimitiveArrayCritical: mg_dvm_gc_pin), the array's address went out as a number
 *    (MG_JOBJ_FIXED: a direct buffer's, GL's), or it is one of the thread's local references (mg_dvm_thread.jni_held);
 *  - LOOSE_IDLE: an attached thread waiting in a wait of the app's with nothing of Java's under way
 *    (mg_dvm_thread.idle_native): as LOOSE_NATIVE, and a word at its start too only for those reasons -- its code can use no
 *    object but through its references, and a register of Rive's command server held its last picture's.
 * Smaller objects stay conservative: what they cost is small. A word let go is counted for the log (big_kept_say). With the
 * table of native code's holds not to be read (its lock was not had before the stop: g_held_read), a word keeps the array.
 */
#define LOOSE_KEPT_MIN (64u * 1024u)
enum { LOOSE_RUNTIME, LOOSE_NATIVE, LOOSE_IDLE };
static bool held_by_native(const mg_jobj *o);
static void held_take(void);
static void held_give(void);

static bool loose_keeps(const marker *k, void *o, mg_addr w)
{
    const mg_jobj *j = (const mg_jobj *)o;
    const mg_dvm_thread *t = k->loose;
    u32 n, i;
    if (!t || k->loose_mode == LOOSE_RUNTIME || j->kind != MG_J_PRIM_ARRAY || MG_DVM_OBJ(o)->size < LOOSE_KEPT_MIN) return true;
    if (k->loose_mode == LOOSE_NATIVE && w == (mg_addr)o) return true;
    if (j->gc & MG_JOBJ_FIXED) return true;
    if (held_by_native(j)) return true;
    if (t->jni_held) {
        n = t->jni_held_at < DVM_JNI_HELD ? t->jni_held_at : DVM_JNI_HELD;
        for (i = 1; i <= n; i++)
            if (t->jni_held[(t->jni_held_at - i) % DVM_JNI_HELD] == j) return true;
    }
    mg_atomic_add(&g_loose_let_go, 1);
    return false;
}

/* What runs on a stopped thread, for its loose words (loose_keeps). */
static u8 loose_mode_of(const mg_dvm_thread *t)
{
    if (t->idle_native) return LOOSE_IDLE;
    if (t->jni_kind == DVM_JNI_NONE && (t->doing == DVM_DOING_NATIVE || t->doing == DVM_DOING_NONE)) return LOOSE_NATIVE;
    return LOOSE_RUNTIME;
}

/* Where a marker's words come from now, until the next (KEPT_NONE when they are not a thread's). */
static void scanning(marker *k, u8 where, const mg_dvm_thread *t, mg_addr lo)
{
    k->src = where;
    k->src_tid = t ? t->id : 0;
    k->src_lo = lo;
}

/* A word that may point into an object, at `at` (0: a register). */
static void reach_word_at(marker *k, mg_addr w, mg_addr at)
{
    void *o;
    if (g_pinning) {
        k->beat++;
        if (w - mg_dvm_evac_lo < mg_dvm_evac_span) mg_dvm_heap_compact_pin(mg_dvm_heap_find(w), PIN_STACKS);
        return;
    }
    o = mg_dvm_heap_find(w);
    if (o && k->loose && !loose_keeps(k, o, w)) return;
    if (reach(k, o) && k->src && MG_DVM_OBJ(o)->size >= BIG_KEPT_BYTES) big_kept_note(k, o, at, w);
}
static void reach_word(marker *k, mg_addr w) { reach_word_at(k, w, 0); }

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
    for (p = from; p + sizeof(mg_addr) <= to; p += sizeof(mg_addr)) reach_word_at(k, *(const mg_addr *)p, p);
}

static void follow(marker *k, void *p)
{
    mg_dvm_obj *o = (mg_dvm_obj *)p;
    mg_jobj *j = &o->j;
    u32 i;
    /* (A stop given up: the by-name fields are the running threads' to move again, and nothing found is of use.) */
    if (stop_lost()) return;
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
 *
 * A round (run_round) is the helpers' to join, not theirs to be waited for: the collecting thread does a round's work
 * itself, each helper that has woken by then takes part of it, and the round ends when those that joined have returned.
 * Each round's work is claimed piece by piece (a thread to stop, a part of the class table, a chunk of the pool, a block
 * to sweep), so any number of threads completes it. Every helper was waited for: Messenger's first collection made its
 * helpers and, the next instant, stopped the app's threads in a round -- one of them inside the shell's making of its
 * Direct2D device, where Windows loads libraries; a thread Windows has just made runs nothing of its own before it has
 * had the loader's lock and the process heap's, so the helpers never came to their round, the round never ended, and the
 * app stood still at its first screen with every thread stopped (Lumia 950, 0.1.0.696). Now the helpers are also waited
 * for where they are made, before anything is stopped (helpers_start, for BORN_WAIT_NS at the most), and each touches
 * there what a thread's first use of would allocate (marker_words_touched).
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
/* Under g_mark_lock: a round that helpers may still join, and how many have; the collector's threads that have started running. */
static bool g_round_open;
static u32 g_joined;
static int g_born;
static mg_cond g_mark_born = MG_COND_INIT;
#define BORN_WAIT_NS 300000000ull      /* how long the first collection waits for the collector's threads to start running */
static void (*volatile g_helper_wakes)(void);   /* the tests': called by a helper woken for a round, before it joins */

void mg_dvm_gc_set_helper_wakes(void (*fn)(void)) { g_helper_wakes = fn; }

/*
 * The priority a marking thread takes for a round: while the app goes on beside it (marking alongside), the lowest, below
 * the app's own threads, which give way to the shell's (mg_app_threads_give_way) -- four markers had the four cores of an
 * HP Elite x3 for up to a second at each of TikTok Lite's collections, every ten seconds, and its frames stopped; with the
 * collection behind (g_hurry), the usual one, so that it ends soon; with the world stopped, above normal (marker_priority). Looked at again as it marks
 * (marker_priority_now). `t_marker_level` the thread's own, as last set (0 where nothing set it: an app's thread that
 * collects with the world stopped is left as it is).
 */
static MG_THREAD_LOCAL int t_marker_level;
/* The thread of collections alongside the app (cycle_main). */
static MG_THREAD_LOCAL bool t_cycle;
/*
 * The collector's threads (its helpers and the thread of collections alongside the app), whose priority hurry() raises from
 * outside: a thread of the lowest priority that the app's threads keep from running would not get to raising its own. And
 * how many times it has, which a marker's next look at its priority goes by (its own level then no longer says it).
 */
static mg_thread *g_marker_threads[MG_DVM_GC_WORKERS + 1];
static volatile i32 g_nmarker_threads, g_raised;
static MG_THREAD_LOCAL i32 t_marker_raised;
static volatile i32 g_marker_background_warned;

static void marker_set_priority(mg_thread *thread, int level)
{
#if defined(__linux__)
    /* Linux has no per-thread priority levels here; batch scheduling keeps alongside-GC work in the background. */
    const int error = mg_thread_set_background(thread, level < 0);
    if (error && !mg_atomic_xchg(&g_marker_background_warned, 1))
        mg_warn("gc: could not set a marker thread's scheduling policy (error %d)", error);
#else
    (void)mg_thread_set_priority(thread, level);
#endif
}

static void marker_priority(void)
{
    /*
     * While the world is stopped or being stopped (g_window), above normal: every Java thread waits for the collector's
     * threads then, the main thread among them, and the app's busy threads above normal -- those not stopped yet, and its
     * native ones -- kept them from the cores. Facebook's collections on the HP Elite x3 (0.1.0.877) took 10 to 50 ms to
     * stop the threads, its feed flung, the main thread stopped among the first.
     */
    const int want = g_alongside && !g_pressed && !g_hurry ? -2 : g_window != WINDOW_NONE ? 1 : 0;
    if (t_marker_level == want && t_marker_raised == g_raised) return;
    t_marker_level = want;
    t_marker_raised = g_raised;
    marker_set_priority(NULL, want);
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

/*
 * This thread's own words of the marking, touched before anything is stopped: where a thread's variables are emulated (the
 * desktop builds: -femulated-tls, mg_crt_bridge.c), a thread's first use of one allocates it from the process heap, and
 * that first use was a helper's first round -- a stop.
 */
static void marker_words_touched(void)
{
    volatile int *level = &t_marker_level;
    volatile i32 *raised = &t_marker_raised;
    (void)*level;
    (void)*raised;
}

/* A thread of the collector's has come to its own code: Windows has finished making it (helpers_start waits for this). */
static void born(void)
{
    marker_words_touched();
    mg_lock_acquire(&g_mark_lock);
    g_born++;
    mg_cond_signal(&g_mark_born);
    mg_lock_release(&g_mark_lock);
}

static MG_HOSTCB void helper_main(void *arg)
{
    int worker = (int)((marker *)arg - g_markers);
    u32 seen = 0;
    born();
    for (;;) {
        void (*fn)(void *arg, int worker) = NULL;
        void (*wakes)(void);
        void *fn_arg = NULL;
        mg_lock_acquire(&g_mark_lock);
        while (g_generation == seen) mg_cond_wait(&g_mark_start, &g_mark_lock);
        mg_lock_release(&g_mark_lock);
        wakes = g_helper_wakes;
        if (wakes) wakes();
        /* The round that woke it, or a later one, while it is open: one that ended meanwhile was done without this thread. */
        mg_lock_acquire(&g_mark_lock);
        seen = g_generation;
        if (g_round_open) {
            fn = g_round_fn;
            fn_arg = g_round_arg;
            g_joined++;
            g_working++;
        }
        mg_lock_release(&g_mark_lock);
        if (!fn) continue;
        marker_priority();
        fn(fn_arg, worker);
        mg_lock_acquire(&g_mark_lock);
        g_finished++;
        mg_cond_signal(&g_mark_end);
        mg_lock_release(&g_mark_lock);
    }
}

static bool watch_start(void);

/*
 * The collector's threads -- the helpers with their stacks, and the stop's watch -- made once, before the first collection
 * stops anything, and waited for until each runs its own code: until then a new thread is Windows' to start (the loader's
 * lock, the process heap), which it could not while a stopped thread held either. One that takes longer than BORN_WAIT_NS
 * is not waited for: it joins the rounds, or watches the stops, from when it has come.
 */
static void helpers_start(void)
{
    int want, i, started = 0, came;
    u64 t0, now;
    if (g_helpers_tried) return;
    g_helpers_tried = true;
    t0 = mg_time_monotonic_ns();
    if (watch_start()) started++;
    want = mg_cpu_count() - 1;
    if (want > MAX_HELPERS) want = MAX_HELPERS;
    if (want >= 1 && !mg_flag("no-parallel-gc"))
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
                started++;
            }
        }
    mg_lock_acquire(&g_mark_lock);
    while (g_born < started && (now = mg_time_monotonic_ns()) < t0 + BORN_WAIT_NS)
        mg_cond_wait_ns(&g_mark_born, &g_mark_lock, t0 + BORN_WAIT_NS - now);
    came = g_born;
    mg_lock_release(&g_mark_lock);
    if (came < started)
        mg_warn("gc: %d of the collector's %d threads have not started running %u ms after they were made: the collection goes on without them",
                started - came, started, (unsigned)((mg_time_monotonic_ns() - t0) / 1000000u));
}

/*
 * `fn` run by the collecting thread (worker 0) and each helper that wakes while it does, until each of them has returned;
 * how many ran it. No helper is waited for to begin: one that cannot run now (see "marking in parallel") is done without.
 */
static int run_round(void (*fn)(void *arg, int worker), void *arg)
{
    int ran;
    mg_lock_acquire(&g_mark_lock);
    g_round_fn = fn;
    g_round_arg = arg;
    g_finished = 0;
    g_joined = 0;
    g_round_open = true;
    g_generation++;
    mg_cond_broadcast(&g_mark_start);
    mg_lock_release(&g_mark_lock);
    fn(arg, 0);
    mg_lock_acquire(&g_mark_lock);
    g_round_open = false;
    while (g_finished < g_joined) mg_cond_wait(&g_mark_end, &g_mark_lock);
    ran = (int)g_joined + 1;
    mg_lock_release(&g_mark_lock);
    return ran;
}

int mg_dvm_gc_share(void (*fn)(void *arg, int worker), void *arg)
{
    if (!g_nhelpers) {
        fn(arg, 0);
        return 1;
    }
    return run_round(fn, arg);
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
    int i, ran;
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
    /* (The collecting thread; each helper counts itself in as it joins the round: helper_main.) */
    g_working = 1;
    g_idle = 0;
    g_any_idle = 0;
    g_done = false;
    mg_lock_release(&g_mark_lock);
    ran = run_round(round, NULL);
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
    if ((u32)ran > G.markers) G.markers = (u32)ran;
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
    g_stopped[g_nstopped].held = 0;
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

/*
 * The stop's watch: a thread of the collector's own that looks, every WATCH_TICK_NS while threads are stopped, whether the
 * stop moves -- a thread stopped, a step begun, a reference looked at by any marking thread (marker.beat) -- and after
 * WATCH_TICKS looks in a row that found nothing moved gives the stop up: it lets every stopped thread go itself, and the
 * collecting thread, when it comes back from whatever kept it, finds the stop given up, reads no more of the threads
 * (stop_lost), frees nothing, clears no reference, and says "not collected" once it is through; the next collection the
 * allocations ask for comes no sooner than a second later (twice as long after each one more given up in a row, a minute
 * at the most), one asked for by the app or by an allocation about to fail at once.
 *
 * What it is for: a stopped thread holds whatever lock it held where it was stopped, and the collecting thread or a
 * helper that asks for that lock waits until the thread goes on, which was never. Everything known to take one is kept
 * out of a stop (see the top of this file), and this is for what is not known: Messenger stood still for ever at its
 * first collection (Lumia 950, 0.1.0.696; "marking in parallel"). A stop given up is a collection put off, by some
 * seconds in which the app did not run.
 *
 * What is left: a marking thread that the system kept from running for the whole wait, in the middle of a stopped
 * thread's frame stack, goes on reading it when the thread runs again (words read as they change keep an object or do
 * not, and nothing is freed; a segment the thread gives back meanwhile would be read after it is gone). And from where
 * the collecting thread has committed the stop (stop_committed: the references are being cleared, the threads let go)
 * nothing is given up.
 */
#define WATCH_TICK_NS 250000000ull
#define WATCH_TICKS 20                 /* 5 s */
#define RETRY_FIRST_MS 1000
#define RETRY_MOST_MS 60000
static mg_lock g_watch_lock = MG_LOCK_INIT;
static mg_cond g_watch_wake = MG_COND_INIT;
static volatile i32 g_watch_ticks = WATCH_TICKS;
static volatile i32 g_stops_given_up;
static const char *volatile g_stop_step = "";       /* what the collecting thread does in the stop, for the log */
/* Under g_watch_lock: the threads of this stop as listed, each not stopped (yet), stopped, or let go by the watch. */
static mg_thread *g_stop_host[MAX_STOPPED];
static mg_dvm_thread *g_stop_thread[MAX_STOPPED];
static volatile i32 g_stop_state[MAX_STOPPED];
static int g_stop_listed;
static const char *g_given_up_step = "";
static u32 g_given_up_ms;
static int g_given_up_running;         /* stops given up one after another */
static volatile i32 g_retry_at;        /* when allocations may ask for a collection again, in ms of the clock (0: now) */
static void (*volatile g_in_stop)(int stop);        /* the tests': called by the collecting thread with the threads stopped */

void mg_dvm_gc_set_in_stop(void (*fn)(int stop)) { g_in_stop = fn; }
void mg_dvm_gc_set_stop_watch(u32 ticks) { mg_atomic_xchg(&g_watch_ticks, ticks ? (i32)ticks : WATCH_TICKS); }
u32 mg_dvm_gc_stops_given_up(void) { return (u32)g_stops_given_up; }

static u32 stop_progress(void)
{
    u32 n = (u32)g_stop_moved + G.main.beat;
    int i;
    for (i = 0; i <= MAX_HELPERS; i++) n += g_markers[i].beat;
    return n;
}

/* The collecting thread begins `step` of a stop (a constant string). */
static void stop_step(const char *step)
{
    g_stop_step = step;
    mg_atomic_add(&g_stop_moved, 1);
}

/* The watch, under its lock: every thread this stop has stopped let go, and those it stops from now on let go at once (stop_some). */
static void threads_let_go(u32 ms)
{
    int i;
    g_given_up_step = g_stop_step;
    g_given_up_ms = ms;
    for (i = 0; i < g_stop_listed; i++) {
        i32 state = mg_atomic_xchg(&g_stop_state[i], 2);
        if (state == 1) mg_thread_suspend_cancel(g_stop_host[i]);
        else if (state == 3) safe_let_go(g_stop_thread[i]);
    }
    mg_atomic_add(&g_stops_given_up, 1);
}

static MG_HOSTCB void watch_main(void *arg)
{
    u32 seen = 0;
    i32 still = 0;
    u64 since = 0;
    bool fresh = true;
    (void)arg;
    born();
    mg_lock_acquire(&g_watch_lock);
    for (;;) {
        u32 now;
        u64 at;
        if (g_window != WINDOW_OPEN) {
            fresh = true;
            mg_cond_wait(&g_watch_wake, &g_watch_lock);
            continue;
        }
        now = stop_progress();
        at = mg_time_monotonic_ns();
        if (fresh || now != seen) {
            fresh = false;
            seen = now;
            still = 0;
            since = at;
        } else if (++still >= g_watch_ticks && at - since >= (u64)g_watch_ticks * WATCH_TICK_NS) {
            /* (Looks counted as well as time: a process Windows suspended and woke has the time gone by and nothing looked at.) */
            if (mg_atomic_cas(&g_window, WINDOW_OPEN, WINDOW_GIVEN_UP) == WINDOW_OPEN) threads_let_go((u32)((at - since) / 1000000u));
            continue;
        }
        mg_cond_wait_ns(&g_watch_wake, &g_watch_lock, WATCH_TICK_NS);
    }
}

/* The watch's thread, made with the helpers (helpers_start); without one, a stop is as long as it takes. */
static bool watch_start(void)
{
    mg_thread *th = mg_thread_start(watch_main, NULL, (size_t)64 << 10, "gc watch");
    if (!th) return false;
    mg_thread_detach(th);
    return true;
}

/* A stop begins: its threads listed, none stopped yet. */
static void window_open(void)
{
    int i;
    mg_lock_acquire(&g_watch_lock);
    for (i = 0; i < g_nstopped; i++) {
        g_stop_host[i] = g_stopped[i].t->host;
        g_stop_thread[i] = g_stopped[i].t;
        g_stop_state[i] = 0;
    }
    g_stop_listed = g_nstopped;
    stop_step("stopping the threads");
    mg_atomic_xchg(&g_window, WINDOW_OPEN);
    mg_cond_signal(&g_watch_wake);
    mg_lock_release(&g_watch_lock);
    /*
     * The collector's threads raised from here, at once, as hurry() raises them: a helper still at the lowest priority from
     * marking alongside would not get to raising its own (marker_priority, which each takes again at its next round).
     */
    {
        i32 k, n = g_nmarker_threads;
        mg_atomic_add(&g_raised, 1);
        for (k = 0; k < n; k++) marker_set_priority(g_marker_threads[k], 1);
    }
}

/*
 * The collecting thread, before what cannot be left half done: whether the stop still holds, and from here on the watch
 * leaves it alone.
 */
static bool stop_committed(void)
{
    const i32 was = mg_atomic_cas(&g_window, WINDOW_OPEN, WINDOW_COMMITTED);
    return was == WINDOW_OPEN || was == WINDOW_COMMITTED;
}

/* Whether allocations are to wait with their next collection (a stop was given up a moment ago). */
static bool stop_put_off(void)
{
    const i32 at = g_retry_at;
    if (!at) return false;
    if ((i32)((u32)(mg_time_monotonic_ns() / 1000000u) - (u32)at) < 0) return true;
    mg_atomic_cas(&g_retry_at, at, 0);
    return false;
}

static void stop_some(void *arg, int worker)
{
    (void)arg;
    (void)worker;
    for (;;) {
        i32 i = mg_atomic_add(&g_stop_next, 1) - 1;
        if (i >= g_nstopped) break;
        mg_lock_acquire(&g_watch_lock);
        if (stop_lost()) {
            mg_lock_release(&g_watch_lock);
            return;
        }
        mg_atomic_add(&g_stop_moved, 1);
        g_stopped[i].held = safe_taken(g_stopped[i].t, &g_stopped[i].regs, &g_stopped[i].safe_epoch,
                                       &g_stopped[i].safe_frames_stable);
        if (g_stopped[i].held) {
            g_stop_state[i] = 3;
            mg_atomic_xchg(&g_stopped[i].asked, 2);
        } else if (mg_thread_suspend_ask(g_stop_host[i])) {
            g_stop_state[i] = 1;
            mg_atomic_xchg(&g_stopped[i].asked, 1);
        } else {
            g_stop_state[i] = 2;
            g_stop_failed = true;
            mg_strlcpy(g_stop_failed_why, "a thread's suspend request failed", sizeof(g_stop_failed_why));
            mg_atomic_xchg(&g_stopped[i].asked, -1);
        }
        mg_lock_release(&g_watch_lock);
    }
    for (;;) {
        i32 i = mg_atomic_add(&g_wait_next, 1) - 1, asked;
        if (i >= g_nstopped) return;
        /* (Asked by another worker, maybe not yet.) */
        while (!(asked = mg_atomic_cas(&g_stopped[i].asked, 0, 0))) {
            if (stop_lost()) return;
            mg_thread_yield();
        }
        if (asked == 2) continue;
        /* Gone: a thread that ended without the host's hook (one the host did not start). Nothing of it is scanned. */
        if (asked < 0 || !mg_thread_suspend_wait(g_stop_host[i], &g_stopped[i].regs)) {
            mg_lock_acquire(&g_watch_lock);
            if (g_stop_state[i] == 1) {
                mg_thread_suspend_cancel(g_stop_host[i]);
                g_stop_state[i] = 2;
            }
            if (!stop_lost()) {
                g_stop_failed = true;
                mg_strlcpy(g_stop_failed_why, "a thread could not be suspended", sizeof(g_stop_failed_why));
            }
            g_stopped[i].t = NULL;
            mg_lock_release(&g_watch_lock);
        }
        mg_atomic_add(&g_stop_moved, 1);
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
    window_open();
    mg_dvm_gc_share(stop_some, NULL);
    mg_lock_acquire(&g_watch_lock);
    if (stop_lost()) {
        g_stop_failed = true;
        mg_lock_release(&g_watch_lock);
        return;
    }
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
    mg_lock_release(&g_watch_lock);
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

/*
 * The threads let go; false when the watch had let them go before (the stop given up): the collection is then one that
 * did not happen (g_stop_failed, with why), said by its caller once the collection's locks are given back.
 */
static bool resume_threads(void)
{
    u64 t0 = mg_time_monotonic_ns();
    u32 wait = RETRY_FIRST_MS;
    i32 at;
    int i;
    if (g_window == WINDOW_NONE) return true;      /* (nothing was stopped: the listing failed) */
    if (stop_committed()) {
        round_ready();
        mg_dvm_gc_share(resume_some, NULL);
        g_resume_ns = mg_time_monotonic_ns() - t0;
        mg_atomic_xchg(&g_window, WINDOW_NONE);
        if (t_cycle) marker_priority();
        g_given_up_running = 0;
        mg_atomic_xchg(&g_retry_at, 0);
        return true;
    }
    /* (The watch's lock: it has let the last thread go by the time it gives this.) */
    mg_lock_acquire(&g_watch_lock);
    mg_atomic_xchg(&g_window, WINDOW_NONE);
    mg_lock_release(&g_watch_lock);
    if (t_cycle) marker_priority();
    g_stop_failed = true;
    snprintf(g_stop_failed_why, sizeof(g_stop_failed_why), "nothing moved for %u ms with the threads stopped (%s): they were let go",
             (unsigned)g_given_up_ms, g_given_up_step);
    g_given_up_running++;
    for (i = 1; i < g_given_up_running && wait < RETRY_MOST_MS; i++) wait *= 2;
    if (wait > RETRY_MOST_MS) wait = RETRY_MOST_MS;
    at = (i32)((u32)(mg_time_monotonic_ns() / 1000000u) + wait);
    mg_atomic_xchg(&g_retry_at, at ? at : 1);
    g_resume_ns = mg_time_monotonic_ns() - t0;
    return false;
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
    /* (A stop given up: the thread runs again, and its segments are its own to give back.) */
    if (!t->stack || t->gc_skip_frames || stop_lost()) return;
    for (i = 0; i < t->nsegs && i < DVM_STACK_SEGS; i++) {
        mg_dvm_reg *base = t->segs[i].base, *end = t->segs[i].sp;
        scanning(k, KEPT_SEGMENT, t, (mg_addr)base);
        if (base && end > base && end <= base + t->segs[i].committed) scan_words(k, (mg_addr)base, (mg_addr)end);
    }
    top = t->sp + DVM_FRAME_MARGIN < t->stack + t->stack_committed ? t->sp + DVM_FRAME_MARGIN : t->stack + t->stack_committed;
    /* (The frames, then the margin above them: told apart for the log, big_kept_say.) */
    scanning(k, KEPT_FRAMES, t, (mg_addr)t->stack);
    if (t->sp > t->stack && t->sp <= top) scan_words(k, (mg_addr)t->stack, (mg_addr)t->sp);
    scanning(k, KEPT_MARGIN, t, (mg_addr)t->stack);
    if (top > t->stack) scan_words(k, (mg_addr)(t->sp > t->stack && t->sp <= top ? t->sp : t->stack), (mg_addr)top);
    scanning(k, KEPT_NONE, NULL, 0);
}

/* The parts still in use of the stacks a thread went on from (mg_dvm_invoke's on_more_stack): each from where it left it to its top. */
static void outer_stacks_scanned(marker *k, mg_dvm_thread *t)
{
    int j, n = t->nouter;
    for (j = 0; j < n && j < DVM_C_STACKS; j++) {
        scanning(k, KEPT_OUTER, t, t->outer_lo[j]);
        if (t->outer_hi[j] > t->outer_lo[j]) scan_words(k, t->outer_lo[j], t->outer_hi[j]);
    }
    scanning(k, KEPT_NONE, NULL, 0);
}

/*
 * Where the collecting thread's own stack is scanned from: the frame of the call that collects on it (mg_dvm_gc,
 * mg_dvm_gc_census), with the registers its callers left there by setjmp -- not the collector's own frames below that.
 * Those hold nothing of the app's, but their words were scanned as roots all the same, buffers never written whole among
 * them (collect's text of the large objects and classes, 1.5 KB; gc_here's line of roots): words left there by earlier
 * calls kept whatever they happened to point into. The natives app's loose-words step had one of its 4 MB int[] kept so,
 * by a word 1.0 to 1.6 KB into the main thread's stack in System.gc, through every collection after (the arm suite, 4 runs
 * in 5 on 2026-12-19, once megler.Preload's allocations beside the step moved where the arrays were made). 0 where no such
 * call is under way on the thread: scanned from scan_own_stack's own frame, as before.
 */
static MG_THREAD_LOCAL mg_addr t_own_from;

static MG_NOINLINE void scan_own_stack(void)
{
    volatile mg_addr here = 0;
    mg_dvm_thread *t = g_collector;
    mg_addr from = (mg_addr)&here;
    if (t && t_own_from > from && t_own_from < t->stack_hi) from = t_own_from;
    scanning(&G.main, KEPT_OWN, t, from);
    if (t && t->stack_hi) scan_words(&G.main, from, t->stack_hi);
    scanning(&G.main, KEPT_NONE, NULL, 0);
    if (t) outer_stacks_scanned(&G.main, t);
}

/* A stopped thread's registers, and its C stack from where it was stopped to its base (and the stacks it went on from). */
static void stopped_scanned(marker *k, int i)
{
    const mg_thread_regs *r = &g_stopped[i].regs;
    mg_dvm_thread *t = g_stopped[i].t;
    mg_addr lo = t->stack_lo, hi = t->stack_hi;
    int j;
    /* (A stop given up: the thread runs again, or was never stopped and these are no registers of its.) */
    if (stop_lost()) return;
    /* (What its loose words keep of large primitive arrays, by what runs on it: loose_keeps.) */
    k->loose = t;
    k->loose_mode = loose_mode_of(t);
    scanning(k, KEPT_REGISTERS, t, 0);
    for (j = 0; j < r->n; j++) reach_word(k, r->r[j]);
    /* (And, of a thread running a signal's handler, the registers of the code the signal interrupted: mg_host.h.) */
    for (j = 0; j < r->n_was; j++) reach_word(k, r->was[j]);
    scanning(k, KEPT_C_STACK, t, r->sp >= lo && r->sp < hi ? r->sp : r->was_sp);
    if (r->sp >= lo && r->sp < hi) scan_words(k, r->sp, hi);
    /* (An interruption that landed on the thread's alternate signal stack: its own from where the code it interrupted was.) */
    else if (r->n_was && r->was_sp >= lo && r->was_sp < hi) scan_words(k, r->was_sp, hi);
    outer_stacks_scanned(k, t);
    k->loose = NULL;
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
/* What the last process_references took, part by part (the second stop's line says it): the references it looked at, the
   objects to finalize it found, and ms for the soft, the weak, the finalizable (what they reach marked) and the phantom. */
static u32 g_refs_n, g_refs_finalized, g_refs_reached, g_refs_weak_cleared, g_refs_phantom_cleared, g_refs_phantom;
static double g_refs_soft_ms, g_refs_weak_ms, g_refs_final_ms, g_refs_phantom_ms;

/*
 * Phantom references whose referent nothing reached: cleared and enqueued before the sweep.
 */
static void phantoms_cleared(void)
{
    u32 i, cleared0 = (u32)G.cleared;
    u64 t0 = mg_time_monotonic_ns();
    g_refs_phantom = 0;
    for (i = 0; i < (u32)G.nfound; i++) {
        mg_jobj *r = G.found[i], *referent;
        volatile mg_jvalue *slots = (volatile mg_jvalue *)mg_dvm_slots(r);
        if (mg_dvm_class_of(r)->gc_ref != 3) continue;
        g_refs_phantom++;
        referent = slots[g_referent].l;
        if (!referent || mg_dvm_heap_is_marked(referent)) continue;
        slots[g_referent].l = NULL;
        G.cleared++;
        enqueue(r);
    }
    g_refs_phantom_cleared = (u32)G.cleared - cleared0;
    g_refs_phantom_ms = (double)(mg_time_monotonic_ns() - t0) / 1e6;
}

static void process_references(bool clear_soft)
{
    u32 i;
    u64 marked0, t0 = mg_time_monotonic_ns(), t1, t2, t3;
    g_refs_n = (u32)G.nfound;
    g_refs_finalized = 0;
    /* (While soft references are kept none is on the list -- follow reaches their referents -- and nothing is to be done for them.) */
    if (!clear_soft && !G.soft_kept) {
        for (i = 0; i < (u32)G.nfound; i++)
            if (mg_dvm_class_of(G.found[i])->gc_ref == 1) reach_ref(mg_dvm_slots(G.found[i])[g_referent].l, NULL);
        drain_all();
    }
    t1 = mg_time_monotonic_ns();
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
    t2 = mg_time_monotonic_ns();
    marked0 = G.main.marked;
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
        g_refs_finalized++;
        reach_ref(o, NULL);
    }
    drain_all();
    g_refs_reached = (u32)(G.main.marked - marked0);
    g_refs_weak_cleared = (u32)G.cleared;
    t3 = mg_time_monotonic_ns();
    g_refs_soft_ms = (double)(t1 - t0) / 1e6;
    g_refs_weak_ms = (double)(t2 - t1) / 1e6;
    g_refs_final_ms = (double)(t3 - t2) / 1e6;
    g_refs_phantom = g_refs_phantom_cleared = 0;
    g_refs_phantom_ms = 0;
    phantoms_cleared();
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
    /* (A stop the watch gave up before it began: nothing of it is of use.) */
    if (stop_lost()) return;
    if (!G.roots_shared) {
        if (g_breakdown_active) roots_start = gc_work_now();
        stop_step("the classes and strings");
        mg_dvm_each_linked_locked(class_roots, NULL);
        t1 = mg_time_monotonic_ns();
        G.classes_ns = t1 - t0;
        mg_dvm_interned_each(string_root, NULL);
        t2 = mg_time_monotonic_ns();
        G.strings_ns = t2 - t1;
        if (g_breakdown_active) gc_work_add(&G.root_work, roots_start);
    }
    stop_step("the exact roots");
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
        stop_step("the classes and strings");
        t1 = mg_time_monotonic_ns();
        g_root_next = 0;
        g_root_class_parts = (mg_dvm_class_buckets() + ROOT_BUCKETS - 1) / ROOT_BUCKETS;
        g_root_string_parts = (mg_dvm_interned_slots() + ROOT_SLOTS - 1) / ROOT_SLOTS;
        shared(roots_round);
        G.classes_ns = mg_time_monotonic_ns() - t1;
    }
    G.classes = G.main.classes;
    G.strings = G.main.strings;
    stop_step("what the exact roots reach");
    drain();
    /* What only the conservative scans find, counted apart: the next phone log says how much that is. */
    G.main.counting_conservative = true;
    t1 = mg_time_monotonic_ns();
    stop_step("the stacks");
    conservative_roots();
    G.stacks_ns = mg_time_monotonic_ns() - t1;
    stop_step("what the stacks reach");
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

static mg_lock g_gc_lock = MG_LOCK_NAMED("the collector's lock");
static MG_THREAD_LOCAL bool t_collecting;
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

/*
 * The time Windows kept the app suspended (frozen, every thread of it), from the shell's word as it is suspended to its
 * word as it resumes (megler_settle_databases, megler_resume_databases): a stop's clock goes on meanwhile, and one of X's
 * second stops on a Lumia 930 said 303,752 ms, all but 150 of them the app minimized and frozen (0.1.0.758). A stop
 * counts it apart. Under its own lock: 64-bit values on a 32-bit host.
 */
static mg_lock g_frozen_lock = MG_LOCK_INIT;
static u64 g_frozen_since, g_frozen_ns;

void mg_dvm_gc_app_frozen(bool frozen)
{
    const u64 now = mg_time_monotonic_ns();
    mg_lock_acquire(&g_frozen_lock);
    if (frozen && !g_frozen_since) {
        g_frozen_since = now;
    } else if (!frozen && g_frozen_since) {
        g_frozen_ns += now - g_frozen_since;
        g_frozen_since = 0;
    }
    mg_lock_release(&g_frozen_lock);
}

/* The time frozen so far, the freeze under way included. */
static u64 frozen_so_far(void)
{
    u64 n;
    mg_lock_acquire(&g_frozen_lock);
    n = g_frozen_ns + (g_frozen_since ? mg_time_monotonic_ns() - g_frozen_since : 0);
    mg_lock_release(&g_frozen_lock);
    return n;
}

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
    MG_ART_ROUTE_VOID(mg_artvm_gc_totals(collections, pause_ns));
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
    /* (ART's collector, when ART runs the app: mg_artvm_native_allocation.) */
    MG_ART_ROUTE_VOID(mg_artvm_native_allocation(bytes));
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
    /* (After a stop that was given up, not at once again: "the stop's watch".) */
    return due() && !stop_put_off();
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

/* With the world stopped: which they are (numbers alone; nothing formatted, no thread's name read). */
static void makers_noted(makers *k)
{
    memset(k, 0, sizeof(*k));
    mg_dvm_threads_each(note_maker, k);
}

/*
 * The line of them, after the threads go on and before the runtime's lock is given back (none of them ends before that):
 * a thread's name is read from its java.lang.Thread and the megabytes are formatted by the C library, which keeps locks
 * of its own for both -- they were taken with the world stopped.
 */
static void makers_said(const makers *k, char *out, size_t n)
{
    size_t at = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < MAKERS && k->t[i] && at + 60 < n; i++) {
        char name[48];
        mg_dvm_thread_label(k->t[i], name, sizeof(name));
        at += (size_t)snprintf(out + at, n - at, "%s%s %.1f MB", i ? ", " : "", name, (double)k->bytes[i] / 1048576.0);
    }
    if (at && at + 30 < n) snprintf(out + at, n - at, " (of %.1f MB)", (double)k->all / 1048576.0);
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
    g_nbig_kept = 0;
    g_loose_let_go = 0;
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

/* After a collection's sweep: arenas little in use emptied, where that pays ("the compaction", below); what it did, for the log. */
static void compact_after(const char *reason, char *said, size_t cap);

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
    u64 t0, tl, t1 = 0, t2 = 0, t3, frozen0, stop_begin, heap_unlocked;
    u32 objects;
    bool ok, clear_soft = !strcmp(reason, "out of memory");
    u32 collector_id;
    bool collector_main = t_main;
    makers made;
    void (*in_stop)(int stop);
    large[0] = classes[0] = 0;
    memset(out, 0, sizeof(*out));
    memset(&made, 0, sizeof(made));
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
    marker_words_touched();
    g_busy = 1;
    g_counting = true;
    t0 = mg_time_monotonic_ns();
    g_collector = mg_dvm_self();
    collector_id = g_collector ? g_collector->id : 0;
    mg_dvm_lock();
    mg_jni_gc_lock(true);
    mg_lock_acquire(&g_final_lock);
    mg_dvm_heap_lock();
    /* (And the by-name fields' list, which the marking reads: no stopped thread is in the middle of adding to it.) */
    mg_lock_acquire(&g_fields_lock);
    /* (And the table of what native code holds, which the loose words' rule reads: loose_keeps.) */
    held_take();
    /*
     * The stop is timed from here: the wait for the locks is the app's threads running, but for those that ask for one of
     * them meanwhile (a thread linking classes holds the runtime's). It was counted in "stop" before.
     */
    tl = mg_time_monotonic_ns();
    frozen0 = frozen_so_far();
    objects = mg_dvm_heap_objects();
    marking_ready(objects, references_now());
    G.soft_kept = sweep && !clear_soft;
    stop_begin = mg_time_monotonic_ns();
    stop_threads_for_gc();
    t1 = mg_time_monotonic_ns();
    ok = !g_stop_failed;
    if (ok) {
        in_stop = g_in_stop;
        if (in_stop) {
            stop_step("the tests' call");
            in_stop(0);
        }
        if (sweep) makers_noted(&made);
        stop_step("clearing the marks");
        mg_dvm_heap_clear_marks();
        g_breakdown_active = sweep;
        mark();
        g_breakdown_active = false;
        /* A census decides nothing: what it found stays as it is. (Nor does a stop the watch gave up.) */
        if (sweep && g_referent >= 0 && stop_committed()) process_references(clear_soft);
    }
    if (!resume_threads()) ok = false;
    t2 = mg_time_monotonic_ns();
    held_give();
    mg_lock_release(&g_fields_lock);
    if (!ok) mg_strlcpy(out->not_collected, g_stop_failed_why, sizeof(out->not_collected));
    else if (sweep) makers_said(&made, out->makers, sizeof(out->makers));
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
    out->locks_ns = tl - t0;
    out->stop_ns = t1 - tl;
    out->mark_ns = t2 - t1;
    out->to_stop_ns = g_to_stop_ns;
    out->resume_ns = g_resume_ns;
    /* (Windows' freeze of the app while it was stopped: said, and not counted as the collection's.) */
    out->frozen_ns = frozen_so_far() - frozen0;
    out->mark_peak = G.peak;
    out->mark_room = G.main.cap;
    out->mark_overflowed = G.rescans > 0;
    mg_lock_release(&g_final_lock);
    mg_jni_gc_lock(false);
    mg_dvm_unlock();
    /* The others go on; the heap stays locked while what nothing reached is freed, so nothing is made meanwhile. */
    if (ok && sweep) {
        mg_dvm_heap_watch_open();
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
    if (ok) big_kept_say(mg_time_monotonic_ns());
    if (ok) {
        mg_atomic_add(&g_collections, 1);
        const u64 paused = out->stop_ns + out->mark_ns + out->sweep_ns;
        g_pause_ns += paused > out->frozen_ns ? paused - out->frozen_ns : 0;
    }
    out->cleared = G.cleared;
    out->enqueued = G.enqueued;
    out->to_finalize = G.finalizable;
    /* (This thread still the collecting one: its own stack is scanned for what it holds.) */
    if (ok && sweep) compact_after(reason, out->compacted, sizeof(out->compacted));
    g_collector = NULL;
    t_collecting = false;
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
    jmp_buf registers;
    const mg_addr outer = t_own_from;
    bool ok;
    mg_dvm_gc_alongside_wait();
    /* (As mg_dvm_gc: the collector's own stack scanned from this frame up.) */
    if (setjmp(registers) == 0 && !outer) t_own_from = (mg_addr)&registers;
    ok = collect("census", false, out);
    t_own_from = outer;
    return ok;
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
static volatile i32 g_alongside_on = -1;     /* -1: not decided yet (the heap's watch, the flag no-concurrent-gc) */
static mg_lock g_cycle_lock = MG_LOCK_NAMED("the collection cycle's lock");
static mg_cond g_cycle_wake = MG_COND_INIT, g_cycle_done = MG_COND_INIT;
static volatile bool g_cycle_asked, g_cycle_running;
static bool g_cycle_thread;
static u64 g_cycles;
typedef struct explicit_cycle {
    bool done, ok;
} explicit_cycle;
static explicit_cycle *g_explicit_cycle;

u64 mg_dvm_gc_alongside_count(void) { return g_cycles; }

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
    if (stop_lost()) return;
    stop_step("the classes and strings");
    if (classes == ROOTS_DIRTY_CLASSES) {
        mg_dvm_threads_each(class_stopped_in, NULL);
        took->dirty_classes = dirty_classes_take(class_roots);
    }
    class_roots_pushed(classes == ROOTS_ALL_CLASSES, strings);
    t1 = mg_time_monotonic_ns();
    stop_step("the exact roots");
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
    stop_step("the stacks");
    conservative_roots();
    G.main.counting_conservative = false;
    took->stacks_ns = mg_time_monotonic_ns() - t2;
}

/*
 * The runtime's locks the collection holds while the world is stopped, so that no stopped thread holds one: the by-name
 * fields' list's among them (it was taken at the second stop, where a thread stopped in mg_dvm_gc_has_fields held it).
 */
static void locks_take(void)
{
    mg_dvm_lock();
    mg_jni_gc_lock(true);
    mg_lock_acquire(&g_final_lock);
    mg_dvm_heap_lock();
    mg_lock_acquire(&g_fields_lock);
}

/* (The by-name fields' list's always: the sweep takes it for each object with such fields that it frees.) */
static void locks_give(bool heap_too)
{
    mg_lock_release(&g_fields_lock);
    mg_lock_release(&g_final_lock);
    mg_jni_gc_lock(false);
    mg_dvm_unlock();
    if (heap_too) mg_dvm_heap_unlock();
}

/* ------------------------------------------------------------ the compaction */

/*
 * The compaction (docs/JAVA.md, "The compaction"): after a collection's sweep, the arenas least in use are emptied, their
 * objects moved into the room the other arenas have, so that the emptied ones become spare blocks and whole arenas go back
 * to the host (mg_dvm_heap_trim). Nothing moved before: an arena kept by a few objects stayed, and a heap that had held
 * much kept its arenas -- X's had 152 MB of them for 107 MB that lived on a 32-bit phone, whose 2 GB of addresses the
 * WebView needs too; and in the collector's own test, the live set let go, a row of it a stray word kept had its arrays in
 * every arena and none was given back (mg_dvm_tests_gc.c, test_gc_heap_near_live).
 *
 * It is a mostly-copying collector's move (Bartlett's): exact references are rewritten, and whatever is held where a
 * reference cannot be rewritten stays where it is -- its block is pinned:
 *  - what the stacks and registers of the runtime's threads, their frame stacks and the stacks they went on from hold (the
 *    conservative scan, as marking does it: an interior pointer counts), and each thread's pending exception, Thread,
 *    monitor it waits for, object it waits on, native call's receiver;
 *  - what C keeps of its own: the JNI layer's global and weak global references (native code holds the address itself),
 *    reflected methods and stand-in statics, the slots C registered (mg_dvm_add_root), the hooks', the proxies', the class
 *    loaders the runtime keeps (mg_dvm_object_roots);
 *  - what native code holds the storage of, from Get<Type>ArrayElements, GetPrimitiveArrayCritical, GetStringChars or
 *    GetStringCritical until its Release (mg_dvm_gc_pin; ART pins the critical ones and copies the others, which is
 *    what native code is written for);
 *  - what is fixed (MG_JOBJ_FIXED): an array whose address went out as a number (VMRuntime.addressOf and
 *    newNonMovableArray, which DirectByteBuffer's memory is), a heap buffer's array given to GL as a pointer, an interned
 *    string (the JIT's code holds string constants' addresses);
 *  - and by kind: Class objects, whatever has C state of its own (`native`) or JNI fields by name, java.lang.Thread
 *    (mg_dvm_gc_class_ready), and an object a stopped thread is still making.
 * Everything else is reached only through references the collector knows -- other objects' fields and elements, the
 * classes' statics, its own lists of finalizable objects and of references for the reference thread -- and those are
 * rewritten: every object in use is walked (the copies too), shared among the collector's threads.
 *
 * The identity hash is the address's (mg_dvm_identity_hash). An object whose hash was asked for is marked so (HASHED);
 * when it moves, the hash its old address gave is kept in a table of the collector's under its new address and the object
 * marked HASH_KEPT, and the hash is read from there from then on; the sweep takes the entry out when the object goes. A
 * thread in the middle of asking holds the object, which is then pinned.
 *
 * It runs at a stop of its own after the sweep (third, after a collection alongside the app), with the runtime's locks:
 * the sweep has freed what died, so there is room, and every cell in use is an object to walk. Between the stop and the
 * resume it allocates nothing: its plan, the spare blocks it needs committed and the table's room are had before.
 */
enum { PIN_ROOTS = 2, PIN_HELD, PIN_FIXED, PIN_KIND, PIN_MAKING };
static const char *const k_pinned_by[] = { "", "the stacks", "the runtime's roots", "native code's holds", "fixed", "their kind", "being made" };

/* What native code holds the storage of (mg_dvm_gc_pin): an open table by address, with how many holds. */
typedef struct held {
    mg_jobj *o;
    i32 n;
} held;
#define HELD_GONE ((mg_jobj *)(mg_addr)1)
static mg_lock g_held_lock = MG_LOCK_INIT;
static held *g_held;
static u32 g_held_cap, g_held_used, g_held_n;
/* The table could not grow: a hold may be missing from it, and nothing is moved from then on. */
static volatile bool g_held_lost;
/* Its lock had by the collection for its stop (held_take): the stop may read it (held_by_native). */
static bool g_held_read;

static u32 address_slot(const void *o, u32 cap) { return (u32)(((mg_addr)o >> 3) * 2654435761u) & (cap - 1); }

static held *held_find(const mg_jobj *o)
{
    u32 i, k;
    for (k = 0, i = g_held_cap ? address_slot(o, g_held_cap) : 0; k < g_held_cap && g_held[i].o; k++, i = (i + 1) & (g_held_cap - 1))
        if (g_held[i].o == o) return &g_held[i];
    return NULL;
}

/* The table's lock had for a collection's stop, after the runtime's other locks, as the compaction has it; and let go. */
static void held_take(void)
{
    mg_lock_acquire(&g_held_lock);
    g_held_read = true;
}
static void held_give(void)
{
    g_held_read = false;
    mg_lock_release(&g_held_lock);
}

/* Whether native code holds o's storage (mg_dvm_gc_pin), for a stop that had the table's lock; true where it cannot tell. */
static bool held_by_native(const mg_jobj *o)
{
    const held *h;
    if (!g_held_read || g_held_lost) return true;
    h = held_find(o);
    return h && h->n > 0;
}

void mg_dvm_gc_pin(mg_jobj *o)
{
    held *h;
    u32 i, k;
    if (!o || !o->dvm) return;
    mg_lock_acquire(&g_held_lock);
    h = held_find(o);
    if (h) {
        h->n++;
    } else {
        if ((g_held_used + 1) * 2 > g_held_cap) {
            u32 cap = 64;
            held *t;
            while (cap < (g_held_n + 1) * 4) cap *= 2;
            t = (held *)calloc(cap, sizeof(*t));
            if (!t) {
                g_held_lost = true;
                mg_lock_release(&g_held_lock);
                return;
            }
            for (k = 0; k < g_held_cap; k++) {
                if (!g_held[k].o || g_held[k].o == HELD_GONE) continue;
                for (i = address_slot(g_held[k].o, cap); t[i].o; i = (i + 1) & (cap - 1)) {}
                t[i] = g_held[k];
            }
            free(g_held);
            g_held = t;
            g_held_cap = cap;
            g_held_used = g_held_n;
        }
        for (i = address_slot(o, g_held_cap); g_held[i].o && g_held[i].o != HELD_GONE; i = (i + 1) & (g_held_cap - 1)) {}
        if (!g_held[i].o) g_held_used++;
        g_held[i].o = o;
        g_held[i].n = 1;
        g_held_n++;
    }
    mg_lock_release(&g_held_lock);
}

void mg_dvm_gc_unpin(mg_jobj *o)
{
    held *h;
    if (!o || !o->dvm) return;
    mg_lock_acquire(&g_held_lock);
    h = held_find(o);
    if (h && --h->n <= 0) {
        h->o = HELD_GONE;
        g_held_n--;
    }
    mg_lock_release(&g_held_lock);
}

/* The identity hashes of objects moved after their hash was asked for (HASH_KEPT): an open table by the new address. */
typedef struct kept {
    const mg_jobj *o;
    u32 hash;
} kept;
#define KEPT_GONE ((const mg_jobj *)(mg_addr)1)
static mg_lock g_kept_lock = MG_LOCK_INIT;
static kept *g_kept;
static u32 g_kept_cap, g_kept_used, g_kept_n;

static kept *kept_find(const mg_jobj *o)
{
    u32 i, k;
    for (k = 0, i = g_kept_cap ? address_slot(o, g_kept_cap) : 0; k < g_kept_cap && g_kept[i].o; k++, i = (i + 1) & (g_kept_cap - 1))
        if (g_kept[i].o == o) return &g_kept[i];
    return NULL;
}

/* Whether one more entry fits: three quarters full at most (tombstones counted). */
static bool kept_fits(void) { return (u64)(g_kept_used + 1) * 4 <= (u64)g_kept_cap * 3; }

/* An entry put in, with the world stopped (kept_fits said yes). */
static void kept_put(const mg_jobj *o, u32 hash)
{
    u32 i;
    for (i = address_slot(o, g_kept_cap); g_kept[i].o && g_kept[i].o != KEPT_GONE; i = (i + 1) & (g_kept_cap - 1)) {}
    if (!g_kept[i].o) g_kept_used++;
    g_kept[i].o = o;
    g_kept[i].hash = hash;
    g_kept_n++;
}

/* Room for `more` entries, made before a stop (the world going on, the table's lock held): false when it cannot be had. */
static bool kept_room(u64 more)
{
    u32 cap = 256, k, i;
    kept *t;
    if ((u64)(g_kept_used + more) * 4 <= (u64)g_kept_cap * 3) return true;
    while ((u64)cap * 3 < (g_kept_n + more) * 8) cap *= 2;
    t = (kept *)calloc(cap, sizeof(*t));
    if (!t) return false;
    for (k = 0; k < g_kept_cap; k++) {
        if (!g_kept[k].o || g_kept[k].o == KEPT_GONE) continue;
        for (i = address_slot(g_kept[k].o, cap); t[i].o; i = (i + 1) & (cap - 1)) {}
        t[i] = g_kept[k];
    }
    free(g_kept);
    g_kept = t;
    g_kept_cap = cap;
    g_kept_used = g_kept_n;
    return true;
}

u32 mg_dvm_gc_kept_hash(const mg_jobj *o)
{
    const kept *k;
    u32 h;
    mg_lock_acquire(&g_kept_lock);
    k = kept_find(o);
    h = k ? k->hash : mg_dvm_address_hash(o);
    mg_lock_release(&g_kept_lock);
    return h;
}

void mg_dvm_gc_hash_gone(const mg_jobj *o)
{
    kept *k;
    mg_lock_acquire(&g_kept_lock);
    k = kept_find(o);
    if (k) {
        k->o = KEPT_GONE;
        g_kept_n--;
    }
    mg_lock_release(&g_kept_lock);
}

/* When it runs (mg_dvm_gc_set_compact), and what the last one did. */
/*
 * The default: 3, where it pays and only short of addresses -- a 32-bit process with less than 256 MB of them free, where
 * an arena given back is what the next allocation of anyone's needs (the WebView's, the shell's). Elsewhere the phones'
 * numbers are to say first (the flag compact-gc turns 1 on for an app).
 */
#ifndef MG_DVM_COMPACT_DEFAULT
#define MG_DVM_COMPACT_DEFAULT 3
#endif
#define COMPACT_EVERY_NS 10000000000ull      /* where it pays: no sooner after the last one than this */
#define COMPACT_EVERY_SHORT_NS 2000000000ull /* ...and short of addresses */
#define COMPACT_OCCUPANCY 50                 /* an arena is emptied below this share of its bytes in use */
#define COMPACT_OCCUPANCY_SHORT 75
#define COMPACT_MIN_ARENAS 4                 /* and not unless that many are */
#define COMPACT_MOST_BYTES (32ull << 20)     /* the objects of the arenas one stop empties, at the most */
static volatile i32 g_compact_mode = -1;
static u64 g_compact_at, g_compact_tried, g_compact_stop_ns;
static mg_dvm_gc_compaction g_compaction;
static volatile u64 g_compacted_bytes;

void mg_dvm_gc_compacted(u32 *count, u64 *bytes)
{
    *count = g_compaction.count;
    *bytes = g_compacted_bytes;
}

void mg_dvm_gc_set_compact(int mode) { mg_atomic_xchg(&g_compact_mode, mode); }

int mg_dvm_gc_compact_mode(void)
{
    if (g_compact_mode < 0) {
        const char *forced = getenv("MEGLER_GC_COMPACT");
        int mode = forced && forced[0] >= '0' && forced[0] <= '3' ? forced[0] - '0'
                   : mg_flag("no-compact-gc")                    ? 0
                   : mg_flag("compact-gc")                       ? 1
                                                                 : MG_DVM_COMPACT_DEFAULT;
        mg_atomic_cas(&g_compact_mode, -1, mode);
    }
    return g_compact_mode;
}

void mg_dvm_gc_last_compaction(mg_dvm_gc_compaction *out)
{
    mg_lock_acquire(&g_gc_lock);
    *out = g_compaction;
    mg_lock_release(&g_gc_lock);
}

/* Why an object may not move (0: it may). */
static int fixed_why(void *p)
{
    mg_dvm_obj *o = (mg_dvm_obj *)p;
    mg_jobj *j = &o->j;
    /* (The stop moves: the stop's watch sees it.) */
    G.main.beat++;
    if (!j->dvm || !o->cls || !j->cls) return PIN_MAKING;
    if (j->gc & MG_JOBJ_FIXED) return PIN_FIXED;
    if (j->kind == MG_J_CLASS || j->native || j->fields || o->cls->gc_fixed) return PIN_KIND;
    if (j->kind == MG_J_OBJ_ARRAY && !j->u.oarr.v) return PIN_MAKING;
    return 0;
}

/* An object whose hash is kept moves only while the table has room for its entry (kept_room made it before the stop). */
static bool may_move(void *p)
{
    const mg_jobj *j = (const mg_jobj *)p;
    return !(j->gc & (MG_JOBJ_HASHED | MG_JOBJ_HASH_KEPT)) || kept_fits();
}

/* An object moved: its identity hash kept under its new address when it had been asked for. */
static void moved_note(void *from, void *to)
{
    mg_jobj *t = (mg_jobj *)to;
    const u8 f = t->gc;
    if (f & MG_JOBJ_HASH_KEPT) {
        kept *k = kept_find((const mg_jobj *)from);
        u32 h = k ? k->hash : mg_dvm_address_hash(from);
        if (k) {
            k->o = KEPT_GONE;
            g_kept_n--;
        }
        kept_put(t, h);
    } else if (f & MG_JOBJ_HASHED) {
        kept_put(t, mg_dvm_address_hash(from));
        /* (The world stopped: a plain write.) */
        t->gc = (u8)(f | MG_JOBJ_HASH_KEPT);
    }
}

static void pin_root(mg_jobj *o, void *user)
{
    (void)user;
    mg_dvm_heap_compact_pin(o, PIN_ROOTS);
}

static void pin_thread(mg_dvm_thread *t, void *user)
{
    (void)user;
    pin_root(t->pending, NULL);
    pin_root(t->peer, NULL);
    pin_root(t->waiting_monitor, NULL);
    pin_root(t->waiting_on, NULL);
    pin_root(t->native_target, NULL);
    pin_root(t->traced, NULL);
    mg_dvm_heap_compact_pin(mg_dvm_heap_find((mg_addr)t->scratch.l), PIN_STACKS);
    /* What JNI handed its native code while the native methods that have it run (mg_dvm_thread.jni_held). */
    if (t->jni_held) {
        u32 n = t->jni_held_at < DVM_JNI_HELD ? t->jni_held_at : DVM_JNI_HELD, k;
        for (k = 1; k <= n; k++) mg_dvm_heap_compact_pin(t->jni_held[(t->jni_held_at - k) % DVM_JNI_HELD], PIN_HELD);
    }
}

/* Every pin, with the world stopped: the roots C keeps, native code's holds, then the stacks and registers. */
static void compact_pins(void)
{
    u32 i;
    mg_dvm_threads_each(pin_thread, NULL);
    mg_dvm_proxy_roots(pin_root, NULL);
    mg_dvm_hook_roots(pin_root, NULL);
    mg_dvm_object_roots(pin_root, NULL);
    mg_jni_gc_roots(pin_root, NULL);
    for (i = 0; i < (u32)g_nroots && i < MAX_ROOTS; i++)
        if (g_roots[i]) pin_root(*g_roots[i], NULL);
    for (i = 0; i < g_held_cap; i++)
        if (g_held[i].o && g_held[i].o != HELD_GONE && g_held[i].n > 0) mg_dvm_heap_compact_pin(g_held[i].o, PIN_HELD);
    G.main.n = 0;
    G.overflow = false;
    g_pinning = true;
    conservative_roots();
    g_pinning = false;
    G.main.n = 0;
}

/* A reference rewritten when what it pointed to has moved. */
static void fix_ref(mg_jobj **slot)
{
    mg_jobj *v = *slot;
    if ((mg_addr)v - mg_dvm_evac_lo < mg_dvm_evac_span) *slot = (mg_jobj *)mg_dvm_heap_moved(v);
}

/* An object's references (as follow() reads them, the referent of a reference included). */
static void fix_object(void *p)
{
    mg_dvm_obj *o = (mg_dvm_obj *)p;
    mg_jobj *j = &o->j;
    u32 i;
    if (j->kind == MG_J_OBJ_ARRAY) {
        if (j->u.oarr.v)
            for (i = 0; i < j->u.oarr.len; i++) fix_ref(&j->u.oarr.v[i]);
    } else if (j->kind != MG_J_PRIM_ARRAY && j->kind != MG_J_STRING && o->cls && o->cls->ref_slots_ready) {
        mg_jvalue *slots = mg_dvm_slots(j);
        for (i = 0; i < o->cls->nref_slots; i++) fix_ref(&slots[o->cls->ref_slots[i]].l);
    }
    if (j->fields)
        for (i = 0; i < (u32)j->nfields; i++)
            if (j->fields[i].is_object) fix_ref(&j->fields[i].v.l);
}

static void fix_class(mg_dvm_class *c, void *user)
{
    int i;
    (void)user;
    fix_ref(&c->init_error);
    if (c->statics)
        for (i = 0; i < c->nsrefs; i++) fix_ref(&c->statics[i].l);
}

static void fix_thread(mg_dvm_thread *t, void *user)
{
    int i;
    (void)user;
    fix_ref(&t->pending);
    fix_ref(&t->traced);
    fix_ref(&t->native_target);
    for (i = 0; i < (int)MG_COUNT(t->jni_locals); i++) fix_ref(&t->jni_locals[i]);
}

/* The classes' statics, a part of the class table at a time, shared among the collector's threads. */
static volatile i32 g_statics_next;
static u32 g_statics_parts;

static void statics_round(void *arg, int worker)
{
    (void)arg;
    (void)worker;
    for (;;) {
        u32 p = (u32)(mg_atomic_add(&g_statics_next, 1) - 1);
        if (p >= g_statics_parts) return;
        mg_dvm_each_linked_part(p * ROOT_BUCKETS, (p + 1) * ROOT_BUCKETS, fix_class, NULL);
    }
}

/* Every reference the collector knows, rewritten: the objects in use, the statics, its own lists, the threads' answers. */
static u32 references_fixed(void)
{
    u32 i, n = mg_dvm_heap_fixup(fix_object);
    g_statics_next = 0;
    g_statics_parts = (mg_dvm_class_buckets() + ROOT_BUCKETS - 1) / ROOT_BUCKETS;
    mg_dvm_gc_share(statics_round, NULL);
    mg_dvm_threads_each(fix_thread, NULL);
    for (i = 0; i < g_nfinalizable; i++) fix_ref(&g_finalizable[i]);
    for (i = 0; i < g_nto_finalize; i++) fix_ref(&g_to_finalize[i]);
    for (i = 0; i < g_nwith_fields; i++) fix_ref(&g_with_fields[i]);
    fix_ref(&g_pending_refs);
    return n;
}

static void compact_after(const char *reason, char *said, size_t cap)
{
    const bool short_of_addresses = g_addresses_free && g_addresses_free < 2 * ADDR_SHORT;
    /* (3: as 1, short of addresses only.) */
    const int asked = mg_dvm_gc_compact_mode(), mode = asked == 3 ? (short_of_addresses ? 1 : 0) : asked;
    mg_dvm_compact_plan plan;
    mg_dvm_compact_moved mv;
    mg_dvm_heap_info before, after;
    u64 t0, t1 = 0, t2 = 0, t3 = 0, t4 = 0, tr = 0, t5, every, frozen = 0;
    u32 released, fixers = 0, k;
    size_t n;
    bool ok, moved = false;
    void (*in_stop)(int stop);
    if (cap) said[0] = 0;
    if (mode <= 0 || g_held_lost) return;
    t0 = mg_time_monotonic_ns();
    every = short_of_addresses ? COMPACT_EVERY_SHORT_NS : COMPACT_EVERY_NS;
    if (mode == 1 && g_compact_at && (t0 - g_compact_at < every || t0 - g_compact_at < 20 * g_compact_stop_ns)) return;
    /* (A plan that found nothing worth it is not made again for a second.) */
    if (mode == 1 && g_compact_tried && t0 - g_compact_tried < 1000000000ull) return;
    g_compact_tried = t0;
    mg_dvm_heap_stats(&before);
    /* (Where it pays: not unless the arenas hold some megabytes more than their objects take.) */
    if (mode == 1 && before.addresses < before.small_bytes + ((u64)COMPACT_MIN_ARENAS << 20)) return;
    memset(&plan, 0, sizeof(plan));
    memset(&mv, 0, sizeof(mv));
    plan.occupancy = mode >= 2 ? 95 : short_of_addresses ? COMPACT_OCCUPANCY_SHORT : COMPACT_OCCUPANCY;
    plan.min_arenas = mode >= 2 || short_of_addresses ? 1 : COMPACT_MIN_ARENAS;
    /* (What one stop copies, where it pays: the arenas' objects of 32 MB at the most, a few tens of ms on a phone.) */
    plan.max_bytes = mode >= 2 ? 0 : COMPACT_MOST_BYTES;
    /* (And only arenas it can empty: none that an object which never moves keeps. The tests' mode moves what it can.) */
    plan.fixed = mode >= 2 ? NULL : fixed_why;
    plan.poison = g_poison;
    locks_take();
    mg_lock_acquire(&g_held_lock);
    mg_lock_acquire(&g_kept_lock);
    if (!mg_dvm_heap_compact_plan(&plan)) {
        mg_lock_release(&g_kept_lock);
        mg_lock_release(&g_held_lock);
        locks_give(true);
        return;
    }
    if (!kept_room(plan.hashed + 256)) {
        mg_dvm_heap_compact_drop(g_poison);
        mg_lock_release(&g_kept_lock);
        mg_lock_release(&g_held_lock);
        locks_give(true);
        return;
    }
    g_compact_at = t0;
    g_busy = 1;
    t1 = mg_time_monotonic_ns();
    frozen = frozen_so_far();
    stop_threads_for_gc();
    t2 = mg_time_monotonic_ns();
    ok = !g_stop_failed;
    if (ok) {
        in_stop = g_in_stop;
        if (in_stop) {
            stop_step("the tests' call");
            in_stop(3);
        }
        stop_step("the compaction's pins");
        compact_pins();
        stop_step("the compaction's kinds of objects");
        mg_dvm_heap_compact_kinds(fixed_why);
        t3 = mg_time_monotonic_ns();
        /* (From here the stop is not given up: what is moved is moved, and every reference to it is rewritten.) */
        if (stop_committed()) {
            stop_step("the compaction's moves");
            moved = mg_dvm_heap_evacuate(may_move, moved_note, &mv);
            t4 = mg_time_monotonic_ns();
            if (moved) fixers = references_fixed();
            tr = mg_time_monotonic_ns();
        }
    }
    if (!resume_threads()) ok = false;
    t5 = mg_time_monotonic_ns();
    frozen = frozen_so_far() - frozen;
    if (frozen > t5 - t1) frozen = t5 - t1;
    if (!t3) t3 = t5;
    if (!t4) t4 = t3;
    if (!tr) tr = t4;
    g_busy = 0;
    mg_lock_release(&g_kept_lock);
    mg_lock_release(&g_held_lock);
    if (moved) mg_dvm_heap_compact_done(g_poison);
    else mg_dvm_heap_compact_drop(g_poison);
    released = mg_dvm_heap_trim(2 * g_budget);
    locks_give(true);
    g_compact_stop_ns = t5 - t1 - frozen;
    g_pause_ns += t5 - t1 - frozen;
    mg_dvm_heap_stats(&after);
    if (!cap) return;
    /* (Nothing moved: said when the stop failed, or there was no room after all; every block pinned is said by nothing.) */
    if (!moved) {
        if (!ok || mv.full)
            snprintf(said, cap, "gc: not compacted after the collection (%s): %s", reason,
                     !ok ? (g_stop_failed_why[0] ? g_stop_failed_why : "the threads could not be stopped") : "no room for a copy");
        return;
    }
    g_compaction.count++;
    g_compacted_bytes += mv.bytes;
    g_compaction.objects = mv.objects;
    g_compaction.bytes = mv.bytes;
    g_compaction.arenas = plan.arenas;
    g_compaction.blocks = mv.blocks;
    g_compaction.pinned_blocks = mv.pinned_blocks;
    g_compaction.kept = mv.kept;
    g_compaction.hashes = g_kept_n;
    g_compaction.arenas_before = before.arenas;
    g_compaction.arenas_after = after.arenas;
    g_compaction.released = released;
    g_compaction.stop_ns = t5 - t1 - frozen;
    g_compaction.references_ns = tr - t4;
    n = (size_t)snprintf(said, cap,
                         "gc: compacted after the collection (%s): moved %u objects (%.1f MB) out of %u blocks of %u arenas below %u%% in use "
                         "(and %u empty ones; %u passed over for objects that never move); stayed %u blocks (", reason, (unsigned)mv.objects,
                         (double)mv.bytes / 1048576.0, (unsigned)mv.blocks, (unsigned)plan.arenas, (unsigned)plan.occupancy,
                         (unsigned)plan.arenas_empty, (unsigned)plan.arenas_fixed, (unsigned)mv.pinned_blocks);
    for (k = 1; k < MG_COUNT(k_pinned_by) && n < cap; k++)
        n += (size_t)snprintf(said + n, cap - n, "%s%s %u", k > 1 ? ", " : "", k_pinned_by[k], (unsigned)mv.pinned_by[k]);
    if (n < cap)
        snprintf(said + n, cap - n,
                 "), %u objects for want of room for their hashes%s; %u identity hashes kept for moved objects; stopped %.1f ms (to stop %.1f, "
                 "the pins %.1f, the moves %.1f, the references %.1f by %u threads%s); the heap's blocks %u MB in %u arenas before, %u MB in %u "
                 "after, %u given back",
                 (unsigned)mv.kept, mv.full ? ", the room ran out" : "", (unsigned)g_kept_n, (double)(t5 - t1 - frozen) / 1e6, (double)(t2 - t1) / 1e6,
                 (double)(t3 - t2) / 1e6, (double)(t4 - t3) / 1e6, (double)(tr - t4) / 1e6, (unsigned)fixers,
                 frozen >= 1000000u ? "; the app frozen by Windows for part of it, not counted" : "", (unsigned)(before.reserved >> 20),
                 (unsigned)before.arenas, (unsigned)(after.reserved >> 20), (unsigned)after.arenas, (unsigned)released);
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

/*
 * The written pages before the second stop ("precleaning", as ART's concurrent collectors clean their cards while the app
 * runs before the pause that remarks): after the marking alongside, the pages written since the watch was started again
 * are asked for and their watch started again at once (mg_dvm_heap_written_reset), every processor's stores under way
 * finished (mg_mem_flush_writes: one made before the watch started again is then read here), and the marked objects on
 * them followed, the app running, by the collecting thread and the helpers; again, while that leaves fewer pages written
 * meanwhile, a few times. The second stop then looks again at the pages written since the last of these only: a page
 * written after its watch was started again is written as far as the watch is concerned. Facebook's second stops on an HP
 * Elite x3 (package 881) spent 12 to 80 ms on 1,000 to 21,000 pages written while the collection marked, most of them what
 * the app made meanwhile (made marked, and followed there).
 *
 * An object read here may be one a thread is making this instant: its cell was zeroed under the heap's lock before it was
 * in use (small_alloc), and the marked objects of a page are listed under that lock (mg_dvm_heap_marked_on_page), so that
 * its header reads as zeros or as written, field by field -- what follow passes over or reads whole (a class or none, an
 * array's elements where they are, its length or 0) -- and the page it is made on is written after its watch started again,
 * to be looked at again. The large objects (the C heap's memory, unwatched) and the objects with fields by name stay the
 * second stop's. Where the host cannot finish the stores under way the pages are not looked at here (the second stop
 * looks at every one); the flag no-gc-preclean does not look at them here either (mg_dvm_gc_set_stop_ways).
 */
#define PRECLEAN_PASSES 4
#define PRECLEAN_FEW 256u              /* written pages so few that the second stop takes them */
static void **g_pre_pages;             /* the pages of a pass (the collector's own, kept from one collection to the next) */
static u32 g_pre_cap, g_pre_n;
static volatile i32 g_pre_next, g_pre_objects;

static void preclean_pages(marker *k)
{
    void *cells[MG_PAGE / 32];
    u32 followed = 0;
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&g_pre_next, 1) - 1), n, i;
        if (at >= g_pre_n) break;
        n = mg_dvm_heap_marked_on_page(g_pre_pages[at], cells, (u32)MG_COUNT(cells));
        for (i = 0; i < n; i++) {
            follow(k, cells[i]);
            marker_priority_now(followed);
        }
        mg_atomic_add(&g_pre_objects, (i32)n);
    }
}

static void preclean_round(void *arg, int worker)
{
    marker *k = &g_markers[worker];
    (void)arg;
    preclean_pages(k);
    mark_shared(k);
}

/* One pass: how many pages it looked at (0: none were written, or none could be listed or flushed). */
static u32 preclean_pass(void)
{
    u32 n = mg_dvm_heap_written_reset(&g_pre_pages, &g_pre_cap);
    if (!n) return 0;
    /*
     * (Where it was found to be had, before any watch was started again here: preclean_on. Not had after all, the watch
     * started again for pages whose stores may not be seen yet: the second stop takes every page for written.)
     */
    if (!mg_mem_flush_writes()) {
        mg_dvm_heap_all_written(true);
        return 0;
    }
    g_pre_n = n;
    g_pre_next = 0;
    if (g_nhelpers) {
        shared(preclean_round);
    } else {
        u32 followed = 0;
        preclean_pages(&G.main);
        while (G.main.n) {
            follow(&G.main, G.main.stack[--G.main.n]);
            marker_priority_now(followed);
        }
    }
    return n;
}

/*
 * The references found while marking alongside, decided about before the second stop, the app running: one whose referent
 * is marked by now keeps it -- a mark, once set, stays until the sweep -- and is neither cleared nor enqueued, and one with
 * no referent has nothing to be decided; they are taken off the list, and the second stop decides about the others and
 * those it finds itself (process_references), a read of the reference, its class and its referent's mark each, twice.
 * Facebook's second stops spent 7 to 20 ms on "the references" (HP Elite x3, package 881). A referent is set only as its
 * reference is made, and a reference found was made before the marking or made marked meanwhile; nothing adds to the list
 * now (no marker runs). How many were taken off. The flag no-gc-preclean leaves them all to the second stop too.
 */
static u32 references_ahead(void)
{
    const i32 n = G.nfound;
    i32 i, kept = 0;
    if (g_referent < 0) return 0;
    for (i = 0; i < n; i++) {
        mg_jobj *r = G.found[i], *referent = ((volatile mg_jvalue *)mg_dvm_slots(r))[g_referent].l;
        if (!referent || mg_dvm_heap_is_marked(referent)) continue;
        G.found[kept++] = r;
    }
    mg_atomic_xchg(&G.nfound, kept);
    return (u32)(n - kept);
}

/* (Their list's lock is the collection's since before the stop: locks_take.) */
static void follow_with_fields(void)
{
    u32 i;
    for (i = 0; i < g_nwith_fields; i++)
        if (mg_dvm_heap_is_marked(g_with_fields[i])) follow(&G.main, g_with_fields[i]);
}

/*
 * Whether the classes and strings are read alongside the app (classes_alongside), and the written pages looked at and the
 * references decided about before the second stop (preclean_pass, references_ahead): -1 as the flags gc-roots-at-stop and
 * no-gc-preclean say, read once; 0 not; 1 so (the tests', which measure both ways). Looking at the pages so also needs the
 * host to finish every processor's stores (mg_mem_flush_writes).
 */
static volatile i32 g_roots_way = -1, g_preclean_way = -1;
static i32 g_flush_had = -1;

void mg_dvm_gc_set_stop_ways(int roots_alongside, int preclean)
{
    mg_atomic_xchg(&g_roots_way, roots_alongside < 0 ? -1 : roots_alongside ? 1 : 0);
    mg_atomic_xchg(&g_preclean_way, preclean < 0 ? -1 : preclean ? 1 : 0);
}

/* (Asked before the first stop, the app running: a flag is a file.) */
static bool roots_later(void)
{
    if (g_roots_way < 0) mg_atomic_xchg(&g_roots_way, mg_flag("gc-roots-at-stop") ? 0 : 1);
    return g_roots_way > 0;
}

/* (The references decided ahead too, which need no watch: references_ahead.) */
static bool ahead_on(void)
{
    if (g_preclean_way < 0) mg_atomic_xchg(&g_preclean_way, mg_flag("no-gc-preclean") ? 0 : 1);
    return g_preclean_way > 0;
}

static bool preclean_on(void)
{
    if (!ahead_on() || !mg_dvm_heap_watched()) return false;
    if (g_flush_had < 0) g_flush_had = mg_mem_flush_writes() ? 1 : 0;
    return g_flush_had > 0;
}

/* What the stops of the collections alongside the app took, summed (mg_dvm_gc_stops_sum); under the collector's lock. */
static mg_dvm_gc_stops g_stops;

void mg_dvm_gc_stops_sum(mg_dvm_gc_stops *out)
{
    mg_lock_acquire(&g_gc_lock);
    *out = g_stops;
    g_stops.first_most_ns = g_stops.second_most_ns = 0;
    mg_lock_release(&g_gc_lock);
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
    u64 t0, tl, t1, t2, t3, t4, t5, t7, tw, tm = 0, tp = 0, td = 0, tq = 0, frozen0, frozen2 = 0, frozen4 = 0, frozen7 = 0;
    u64 faults0, faults1 = 0, faults2 = 0, faults3 = 0;   /* the process's page faults at each stop's start and end */
    u64 first_stop_begin, stop_begin, heap_unlocked = 0;
    u64 first_to_stop = 0, second_to_stop = 0, first_resume = 0, second_resume = 0;
    /* (t8 the sweep alongside the app done, t9 the heap unlocked after it; locked_ns the heap's lock held after the second stop.) */
    u64 t8 = 0, t9, locked_ns;
    u32 objects, written = 0, pending = 0, released = 0, since0 = 0, native0 = 0, followed = 0, decommitted = 0;
    u32 precleaned = 0, preclean_rounds = 0, fresh_objects = 0, string_slots = 0;
    u32 pages_precleaned = 0, passes = 0, ahead = 0;
    u64 preclean_ns = 0, classes_alongside_ns = 0, tc0, tc = 0;
    u64 held = 0, black = 0, traced = 0;
    const bool later = roots_later(), preclean = preclean_on(), decide_ahead = ahead_on();
    char made_by[200], large[600], classes[900], compacted[600];
    bool ok, hurried, barrier_was = false, swept_alongside = false;
    mg_dvm_gc_result r;
    mg_dvm_heap_info hi;
    roots_took first, second;
    makers made;
    void (*in_stop)(int stop);
    memset(&r, 0, sizeof(r));
    memset(&hi, 0, sizeof(hi));
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    memset(&made, 0, sizeof(made));
    made_by[0] = large[0] = classes[0] = 0;
    mg_lock_acquire(&g_gc_lock);
    helpers_start();
    t_collecting = true;
    marker_words_touched();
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
    locks_take();
    held_take();
    /* (Timed from here, as the second stop is: the wait for the locks is the app running, but for whoever asks for one meanwhile.) */
    tl = mg_time_monotonic_ns();
    frozen0 = frozen_so_far();
    faults0 = mg_mem_page_faults();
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
        in_stop = g_in_stop;
        if (in_stop) {
            stop_step("the tests' call");
            in_stop(1);
        }
        makers_noted(&made);
        stop_step("clearing the marks");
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
        string_slots = mg_dvm_interned_slots();
        roots_pushed(&first, later ? ROOTS_NO_CLASSES : ROOTS_ALL_CLASSES, !later);
    }
    faults1 = mg_mem_page_faults();
    /* (Given up by the watch: nothing is marked alongside, and what is made is made unmarked again -- the heap is locked.) */
    if (!resume_threads()) ok = false;
    if (!ok) {
        mg_dvm_heap_alloc_black(false);
        mg_atomic_xchg(&g_barrier_active, 0);
    }
    g_busy = 0;
    t2 = mg_time_monotonic_ns();
    first_to_stop = g_to_stop_ns;
    first_resume = g_resume_ns;
    frozen2 = frozen_so_far();
    if (ok) makers_said(&made, made_by, sizeof(made_by));
    held_give();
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
    if (later) {
        tc0 = mg_time_monotonic_ns();
        string_slots = classes_alongside(&followed);
        classes_alongside_ns = mg_time_monotonic_ns() - tc0;
    }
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
    /* The pages written meanwhile looked at again, the app running, while each pass leaves fewer (the written pages before the second stop). */
    g_pre_objects = 0;
    if (preclean) {
        u32 last = ~0u;
        tc = mg_time_monotonic_ns();
        while (passes < PRECLEAN_PASSES) {
            const u32 n = preclean_pass();
            if (!n) break;
            passes++;
            pages_precleaned += n;
            if (n < PRECLEAN_FEW || n > last / 2 || g_hurry) break;
            last = n;
        }
        tc = mg_time_monotonic_ns() - tc;
    }
    if (decide_ahead) ahead = references_ahead();
    g_alongside = false;
    hurried = g_hurry != 0;
    if (t_cycle) marker_priority();
    t3 = mg_time_monotonic_ns();
    /* The second stop. */
    locks_take();
    held_take();
    t4 = mg_time_monotonic_ns();
    frozen4 = frozen_so_far();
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
        in_stop = g_in_stop;
        if (in_stop) {
            stop_step("the tests' call");
            in_stop(2);
        }
        roots_pushed(&second, barrier_was ? ROOTS_DIRTY_CLASSES : ROOTS_ALL_CLASSES, mg_dvm_interned_slots() != string_slots);
        tp = mg_time_monotonic_ns();
        stop_step("the written pages' objects");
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
        stop_step("what the written pages' objects reach");
        drain();
        while (G.overflow) heap_rescan_marked();
        if (barrier_was) {
            statics_verify();
            large_verify();
        }
        tq = mg_time_monotonic_ns();
        td = tq - td;
        /* (From here the stop is not given up; one given up before clears no reference, and nothing is freed after it.) */
        if (g_referent >= 0 && stop_committed()) process_references(false);
        tq = mg_time_monotonic_ns() - tq;
    }
    faults3 = mg_mem_page_faults();
    if (!resume_threads()) ok = false;
    t7 = mg_time_monotonic_ns();
    second_to_stop = g_to_stop_ns;
    second_resume = g_resume_ns;
    frozen7 = frozen_so_far();
    held_give();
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
    if (ok) big_kept_say(mg_time_monotonic_ns());
    if (ok) {
        /* (Windows' freezes of the app while it was stopped: said, and not counted as the collection's.) */
        const u64 fz1 = frozen2 - frozen0 < t2 - tl ? frozen2 - frozen0 : t2 - tl, fz2 = frozen7 - frozen4 < t7 - t4 ? frozen7 - frozen4 : t7 - t4;
        const u64 s1 = t2 - tl - fz1, s2 = t7 - t4 - fz2;
        char frozen[120];
        frozen[0] = 0;
        if (fz1 + fz2 >= 1000000u)
            snprintf(frozen, sizeof(frozen), "; the app frozen by Windows %.1f ms and %.1f ms of them, not counted", (double)fz1 / 1e6, (double)fz2 / 1e6);
        mg_atomic_add(&g_collections, 1);
        g_pause_ns += s1 + s2 + locked_ns;
        g_stops.collections++;
        g_stops.first_ns += s1;
        g_stops.second_ns += s2;
        if (s1 > g_stops.first_most_ns) g_stops.first_most_ns = s1;
        if (s2 > g_stops.second_most_ns) g_stops.second_most_ns = s2;
        g_stops.first_roots_ns += first.classes_ns;
        g_stops.second_roots_ns += second.classes_ns;
        g_stops.stacks_ns += first.stacks_ns + second.stacks_ns;
        g_stops.written_ns += tp;
        g_stops.written_pages += written;
        g_stops.references_ns += tq;
        g_stops.alongside_roots_ns += classes_alongside_ns;
        g_stops.precleaned_pages += pages_precleaned;
        g_stops.preclean_passes += passes;
        g_stops.preclean_ns += tc;
        g_stops.references_ahead += ahead;
        mg_dvm_heap_stats(&hi);
        /* (What each stop's time went to, part by part: the stops of Spotify's on a Lumia 650 were 85 to 180 ms, package 664.) */
        mg_info("gc: alongside the app: stopped %.1f ms and %.1f ms (the runtime's locks waited for %.1f and %.1f before them, the app running; to "
                "stop %.1f and %.1f; at the first the marks %.1f, the classes and "
                "strings %.1f, the other exact roots %.1f -- the JNI layer's %.1f --, the stacks %.1f; at the second the classes and strings "
                "%.1f, the other exact roots %.1f -- the JNI layer's %.1f --, the stacks %.1f, %u written pages' objects + %u changed objects %.1f, what they reach "
                "%.1f, the references %.1f; page faults %u and %u); the write watch started again before in %.1f; marked alongside in %.1f ms "
                "by %u threads%s (the classes and strings %.1f of it; %u written pages looked at again in %u passes, %u objects, %.1f ms; "
                "%u references decided ahead); sweep %.1f by %u%s, the heap locked %.1f of it; freed %.1f MB (%u objects), live %.1f MB as traced, the heap %.1f MB with %.1f MB made "
                "while it marked (%u objects in all); the budget %.1f MB; the heap's blocks %u MB in %u arenas, %u given back; the mark "
                "stack's most %u of %u%s; %u threads stopped (%u held where they waited)%s%s%s",
                (double)s1 / 1e6, (double)s2 / 1e6, (double)(tl - t0) / 1e6, (double)(t4 - t3) / 1e6, (double)(t1 - tl) / 1e6, (double)(t5 - t4) / 1e6,
                (double)tm / 1e6,
                (double)first.classes_ns / 1e6, (double)first.exact_ns / 1e6, (double)first.jni_ns / 1e6, (double)first.stacks_ns / 1e6,
                (double)second.classes_ns / 1e6, (double)second.exact_ns / 1e6, (double)second.jni_ns / 1e6, (double)second.stacks_ns / 1e6,
                (unsigned)written, (unsigned)pending, (double)tp / 1e6, (double)td / 1e6, (double)tq / 1e6, (unsigned)(faults1 - faults0),
                (unsigned)(faults3 - faults2), (double)tw / 1e6, (double)(t3 - t2) / 1e6, (unsigned)G.markers,
                hurried ? ", behind and hurried" : "", (double)classes_alongside_ns / 1e6, (unsigned)pages_precleaned, (unsigned)passes,
                (unsigned)g_pre_objects, (double)tc / 1e6, (unsigned)ahead, (double)r.sweep_ns / 1e6, (unsigned)r.sweepers,
                swept_alongside ? " alongside the app" : "", (double)locked_ns / 1e6, (double)r.freed_bytes / 1048576.0,
                (unsigned)r.freed_objects, (double)traced / 1048576.0, (double)held / 1048576.0, (double)black / 1048576.0,
                (unsigned)mg_dvm_heap_objects(), (double)g_budget / 1048576.0, (unsigned)(hi.reserved >> 20), (unsigned)hi.arenas,
                (unsigned)released, (unsigned)G.peak, (unsigned)G.main.cap, G.rescans ? ", overflowed" : "", (unsigned)g_nstopped,
                (unsigned)g_nheld, made_by[0] ? "; made since the last by " : "", made_by, frozen);
        /* (The references at the second stop, part by part: Play Store's on the Leap were 71 and 143 ms of it, 2026-12-16.) */
        if (tq >= 10000000u || g_refs_phantom_ms >= 10)
            mg_info("gc: the references at the second stop: %u looked at; soft %.1f ms, weak %.1f, to finalize %u and what they reach %u "
                    "objects %.1f; phantom %.1f (%u of them, %u cleared; weak and soft cleared, %u)",
                    (unsigned)g_refs_n, g_refs_soft_ms, g_refs_weak_ms, (unsigned)g_refs_finalized, (unsigned)g_refs_reached, g_refs_final_ms,
                    g_refs_phantom_ms, (unsigned)g_refs_phantom, (unsigned)g_refs_phantom_cleared, (unsigned)g_refs_weak_cleared);
        compact_after("alongside the app", compacted, sizeof(compacted));
        if (compacted[0]) mg_info("%s", compacted);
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

/* How long the calling thread has waited for collections alongside the app to end (mg_dvm_gc_waited_self). */
static MG_THREAD_LOCAL u64 t_gc_waited;

u64 mg_dvm_gc_waited_self(void) { return t_gc_waited; }

void mg_dvm_gc_alongside_wait(void)
{
    u64 from = 0;
    /* (A thread holding the runtime's lock does not wait: the collection's stops take that lock.) */
    if (mg_dvm_lock_mine() || t_collecting) return;
    mg_lock_acquire(&g_cycle_lock);
    while (g_cycle_running || g_cycle_asked) {
        if (!from) from = mg_time_monotonic_ns();
        mg_thread_wait_say("a collection alongside the app to end (two budgets made since the last)");
        mg_cond_wait(&g_cycle_done, &g_cycle_lock);
    }
    mg_lock_release(&g_cycle_lock);
    if (from) t_gc_waited += mg_time_monotonic_ns() - from;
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
    u64 until;
    MG_ART_ROUTE_VOID(mg_artvm_run_finalization());
    until = mg_time_monotonic_ns() + 10000000000ull;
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
        for (i = 0; i < n; i++) marker_set_priority(g_marker_threads[i], 0);
    }
}

static bool gc_here(const char *reason, mg_dvm_gc_result *out);

/* (The collector's work on a thread of the runtime's, for the processor's profile: its own threads are known by their names.) */
bool mg_dvm_gc(const char *reason, mg_dvm_gc_result *out)
{
    jmp_buf registers;
    mg_addr outer;
    u8 was;
    bool ok;
    /* ART's collector, when ART runs the app (mg_artvm_gc): Megler's own does not run then. */
    if (mg_artvm_routed()) {
        if (out) memset(out, 0, sizeof(*out));
        return mg_artvm_gc(reason);
    }
    outer = t_own_from;
    was = mg_dvm_doing_self(DVM_DOING_GC);
    /* (Its callers' registers onto its frame: the collector's own stack is scanned from here up, t_own_from.) */
    if (setjmp(registers) == 0 && !outer) t_own_from = (mg_addr)&registers;
    ok = gc_here(reason, out);
    t_own_from = outer;
    mg_dvm_done_self(was);
    return ok;
}

static bool gc_here(const char *reason, mg_dvm_gc_result *out)
{
    mg_dvm_gc_result r;
    bool ok;
    /*
     * One due to allocation marks alongside the app. Short of addresses (addresses_short) it stopped the app while it marked,
     * so that nothing made meanwhile was kept: Subway Surfers on the HP Elite x3 (0.1.0.887, its ad WebView and Google Play
     * services beside the game in 2 GB, 128 MB free and less) then stood still 170 to 280 ms every 0.6 to 1.2 s, the game's
     * own threads with the rest though they allocated nothing, its frames 0.5 to 16 a second. ART stops no thread to mark: an
     * allocating thread that finds the heap at its limit waits for the collection, and the others go on. So it is here: short
     * of addresses the collection marks alongside, and every thread that makes anything after the budget it was asked at
     * waits for it (one budget's worth, the main thread too), its markers not giving way to the app (hurry): what is made
     * meanwhile is what the threads had made when they came to wait, as little as at a stop.
     */
    if (!out && !strcmp(reason, "allocation") && alongside_on() && cycle_ask()) {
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
        const bool short_of_addresses = addresses_short();
        u64 times = short_of_addresses || memory_pressed() ? 1 : 2, made = (u64)(u32)g_since;
        if (t_main && !short_of_addresses) times++;
        if (short_of_addresses || made > g_budget + g_budget / 2 || made > times * g_budget) hurry();
        if (made > times * g_budget) mg_dvm_gc_alongside_wait();
        return true;
    }
    /*
     * System.gc waits for a new concurrent cycle unless this thread holds the runtime's lock or is already collecting.
     */
    if (!out && !strcmp(reason, "System.gc") && g_dvm.running && alongside_on() && !addresses_short() &&
        !mg_dvm_lock_mine() && !t_collecting) {
        explicit_cycle request = { false, false };
        bool asked;
        mg_lock_acquire(&g_cycle_lock);
        while (g_cycle_running || g_cycle_asked) {
            mg_thread_wait_say("System.gc's collection");
            mg_cond_wait(&g_cycle_done, &g_cycle_lock);
        }
        asked = cycle_ask_locked();
        if (asked) {
            g_explicit_cycle = &request;
            while (!request.done) {
                mg_thread_wait_say("System.gc's collection");
                mg_cond_wait(&g_cycle_done, &g_cycle_lock);
            }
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
        char frozen[96];
        frozen[0] = 0;
        if (r.frozen_ns >= 1000000u)
            snprintf(frozen, sizeof(frozen), "; of it %.1f ms the app frozen by Windows, not counted", (double)r.frozen_ns / 1e6);
        mg_info("gc: %s: %.1f ms (the runtime's locks waited for %.1f before, the app running; stop %.1f, mark %.1f by %u threads: %s, the "
                "stacks %.1f, the rest following references; sweep %.1f by %u%s); freed "
                "%.1f MB (%u objects), live %.1f MB (%u objects); the budget %.1f MB; the heap's blocks %u MB in %u arenas, %u given back; the "
                "mark stack's most %u of %u%s; %u threads stopped (%u held where they waited); %.2f MB (%u objects) found only through a conservative root%s%s",
                reason, (double)(r.stop_ns + r.mark_ns + r.sweep_ns) / 1e6, (double)r.locks_ns / 1e6, (double)r.stop_ns / 1e6, (double)r.mark_ns / 1e6,
                (unsigned)r.markers,
                roots, (double)r.stacks_ns / 1e6, (double)r.sweep_ns / 1e6, (unsigned)r.sweepers, frozen,
                (double)r.freed_bytes / 1048576.0, (unsigned)r.freed_objects, (double)r.live_bytes / 1048576.0, (unsigned)r.live_objects,
                (double)g_budget / 1048576.0, (unsigned)(hi.reserved >> 20), (unsigned)hi.arenas, (unsigned)r.arenas_released,
                (unsigned)r.mark_peak, (unsigned)r.mark_room, r.mark_overflowed ? ", overflowed" : "", (unsigned)r.threads_stopped,
                (unsigned)r.threads_held, (double)r.conservative_bytes / 1048576.0, (unsigned)r.conservative, r.makers[0] ? "; made since the last by " : "", r.makers);
        mg_info("gc pause: mode=stw duration=%.3f ms stop=%.3f ms mark=%.3f ms heap-lock-sweep=%.3f ms markers=%u",
                (double)(r.stop_ns + r.mark_ns) / 1e6, (double)r.stop_ns / 1e6,
                (double)r.mark_ns / 1e6, (double)r.sweep_ns / 1e6, (unsigned)r.markers);
    }
    }
    if (r.compacted[0]) mg_info("%s", r.compacted);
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
