#include "../core/src/mg_core.h"
#include "../core/src/dvm/mg_dvm_internal.h"
#include "../core/src/jni/mg_jni.h"
#include "../core/src/bionic/mg_bionic.h"
#include "../core/src/bionic/mg_fd.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static mg_jobj *references, *live, *jni_global;
static volatile i32 mutator_stop;
static mg_jobj *reused;
static bool refill_ok;
static const u32 reuse_sizes[] = { 112, 160, 224 };

static void MG_HOSTCB refill(void *unused)
{
    u32 i;
    (void)unused;
    mg_dvm_self();
    refill_ok = true;
    for (i = 0; i < reused->u.oarr.len; i++) {
        mg_jobj *node;
        i32 length = (i32)((reuse_sizes[i % MG_COUNT(reuse_sizes)] - MG_DVM_HEADER) / sizeof(mg_jobj *));
        if (reused->u.oarr.v[i]) continue;
        node = mg_dvm_new_array("[Ljava/lang/Object;", length);
        if (!node) { refill_ok = false; break; }
        mg_dvm_ref_store(&node->u.oarr.v[0], references);
        mg_dvm_ref_store(&node->u.oarr.v[1], node);
        mg_dvm_ref_store(&reused->u.oarr.v[i], node);
    }
}

static bool reused_valid(void)
{
    u32 i;
    for (i = 0; i < reused->u.oarr.len; i++) {
        mg_jobj *node = reused->u.oarr.v[i];
        u32 length = (u32)((reuse_sizes[i % MG_COUNT(reuse_sizes)] - MG_DVM_HEADER) / sizeof(mg_jobj *));
        if (!node || node->kind != MG_J_OBJ_ARRAY || node->u.oarr.len != length ||
            node->u.oarr.v[0] != references || node->u.oarr.v[1] != node) return false;
    }
    return true;
}

static void test_reuse(void)
{
    enum { COUNT = 96000, ROUNDS = 4 };
    mg_dvm_heap_info peak, after;
    mg_thread *thread;
    u32 i;
    int round;
    mg_dvm_gc_set_poison(false);
    mg_dvm_gc_set_alongside(true);
    reused = mg_dvm_new_array("[Ljava/lang/Object;", COUNT);
    CHECK(reused != NULL);
    if (!reused) return;
    mg_dvm_add_root(&reused);
    for (round = 0; round < ROUNDS; round++) {
        thread = mg_thread_start(refill, NULL, 256 * 1024, "heap reuse");
        CHECK(thread != NULL);
        if (!thread) return;
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
        mg_thread_join(thread);
        CHECK(refill_ok);
        CHECK(reused_valid());
        mg_dvm_heap_stats(&peak);
        for (i = 0; i < COUNT; i++)
            if (i % 17) mg_dvm_ref_store(&reused->u.oarr.v[i], NULL);
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
        thread = mg_thread_start(refill, NULL, 256 * 1024, "free cell reuse");
        CHECK(thread != NULL);
        if (!thread) return;
        mg_thread_join(thread);
        CHECK(refill_ok);
        CHECK(reused_valid());
        mg_dvm_gc_ref_barrier(reused->u.oarr.v);
        memset(reused->u.oarr.v, 0, COUNT * sizeof(mg_jobj *));
        mg_dvm_gc_ref_barrier_end(reused->u.oarr.v);
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
        mg_dvm_heap_lock();
        mg_dvm_heap_trim(0);
        mg_dvm_heap_unlock();
        mg_dvm_heap_stats(&after);
        CHECK(after.arenas < peak.arenas);
        printf("reuse round=%d peak-arenas=%u retained-arenas=%u released=%u\n",
               round, peak.arenas, after.arenas, after.released);
    }
    reused = NULL;
    mg_dvm_gc_set_poison(true);
}

enum { INTERNED = 30000, CHAIN = 30000 };
static mg_jobj *interned[INTERNED];
static volatile i32 interned_n, racing_stop, head_gen, head_watch_stop;
static bool interning_ok = true;
/* The chain the static stash leads through, from its head to its end, an array whose one slot holds the moved object. */
static mg_jobj *chain_head, *chain_end;
static u32 raced_by_static, raced_by_code, lost_moved, tried[2];
static u64 move_ns[2];

static mg_jobj *intern_named(u32 i)
{
    char name[40];
    snprintf(name, sizeof(name), "gc-watch-interned-%u", i);
    return mg_dvm_intern_string(mg_dvm_new_string(name));
}

/* Not inlined: its slot, on the stack, a conservative root, is below the caller's frame, which scrub_stack clears. */
static MG_NOINLINE mg_jobj *watch_static(const char *name)
{
    mg_jvalue v;
    v.l = NULL;
    return mg_dvm_get_static("t/WatchStatics", name, &v) ? v.l : NULL;
}

static bool moved_valid(mg_jobj *o) { return o && o->kind == MG_J_OBJ_ARRAY && o->u.oarr.len == 4 && o->u.oarr.v[1] == o; }

/* The moved object in the one or the other: the static holder, or the chain's end. */
static bool holder_valid(void)
{
    mg_jobj *h = watch_static("holder");
    if (watch_static("stash") != chain_head) return false;
    return h ? chain_end->u.oarr.v[0] == NULL && moved_valid(h) : moved_valid(chain_end->u.oarr.v[0]);
}

/*
 * The C stack is a conservative root: the moved object is only ever on the stack of the calls below, and the stack below
 * is scrubbed after each.
 */
static MG_NOINLINE void scrub_stack(void)
{
    volatile mg_addr pad[2048];
    u32 i;
    for (i = 0; i < MG_COUNT(pad); i++) pad[i] = 0;
}

static MG_NOINLINE bool moved_marked(void)
{
    mg_jobj *h = watch_static("holder");
    return mg_dvm_gc_marked(h ? h : chain_end->u.oarr.v[0]);
}

/* Whole after the collection: freed, it would be poisoned (0xDB, never handed out again). Its marks the next collection clears. */
static MG_NOINLINE bool moved_alive(void)
{
    mg_jobj *h = watch_static("holder");
    return moved_valid(h ? h : chain_end->u.oarr.v[0]);
}

/* Into the static holder, by the runtime's store or by the code's sput-object, then out of the chain's end. */
static MG_NOINLINE bool move_in(bool by_code)
{
    mg_jvalue v;
    v.l = chain_end->u.oarr.v[0];
    if (!moved_valid(v.l)) return false;
    if (by_code ? !mg_dvm_call_static("t/WatchStatics", "set", "(Ljava/lang/Object;)V", &v, NULL)
                : !mg_dvm_set_static("t/WatchStatics", "holder", v))
        return false;
    mg_dvm_ref_store(&chain_end->u.oarr.v[0], NULL);
    /* (The frame stack's words above its top are a conservative root, and set's parameter stays there: forget, of the same
       frame, writes null over it.) */
    v.l = NULL;
    return !by_code || mg_dvm_call_static("t/WatchStatics", "forget", "(Ljava/lang/Object;)V", &v, NULL);
}

/* Back to the chain's end (if out of it), between collections. */
static MG_NOINLINE bool move_out(void)
{
    mg_jvalue v;
    mg_jobj *h = watch_static("holder");
    if (!h) return true;
    if (!moved_valid(h)) return false;
    mg_dvm_ref_store(&chain_end->u.oarr.v[0], h);
    v.l = NULL;
    return mg_dvm_set_static("t/WatchStatics", "holder", v);
}

static MG_NOINLINE bool make_chain(void)
{
    mg_jobj *o = mg_dvm_new_array("[Ljava/lang/Object;", 4), *node;
    mg_jvalue v;
    u32 i;
    if (!o) return false;
    mg_dvm_ref_store(&o->u.oarr.v[1], o);
    node = chain_end = mg_dvm_new_array("[Ljava/lang/Object;", 1);
    if (!node) return false;
    mg_dvm_ref_store(&node->u.oarr.v[0], o);
    for (i = 0; i < CHAIN; i++) {
        mg_jobj *n = mg_dvm_new_array("[Ljava/lang/Object;", 1);
        if (!n) return false;
        mg_dvm_ref_store(&n->u.oarr.v[0], node);
        node = n;
    }
    chain_head = v.l = node;
    if (!mg_dvm_set_static("t/WatchStatics", "stash", v)) return false;
    /* (Their first calls compile them, where the JIT compiles at the first jump back.) */
    v.l = NULL;
    return mg_dvm_call_static("t/WatchStatics", "set", "(Ljava/lang/Object;)V", &v, NULL) &&
           mg_dvm_call_static("t/WatchStatics", "forget", "(Ljava/lang/Object;)V", &v, NULL);
}

/*
 * The watched object (the chain's head, or a large array's last element) marked again (head_gen counts it): the collector
 * has read the class's statics, or followed the large array. Watched from a thread the runtime does not know, neither
 * stopped nor scanned, so that the object is not on a stack or in registers the collector reads.
 */
static void MG_HOSTCB watch_head(void *watched)
{
    bool was = true;
    while (!mg_atomic_cas(&head_watch_stop, 0, 0)) {
        volatile u32 spin;
        bool now = mg_dvm_gc_marked((mg_jobj *)watched);
        if (now && !was) mg_atomic_add(&head_gen, 1);
        was = now;
        /* (The heap's lock, not taken again at once: its other takers would wait.) */
        for (spin = 0; spin < 256; spin++) {}
    }
}

/* Until the head is marked again after gen; false after a second. */
static bool head_marked_wait(i32 gen)
{
    u64 until = mg_time_monotonic_ns() + 1000000000ull;
    while (mg_atomic_cas(&head_gen, 0, 0) == gen) {
        volatile u32 spin;
        for (spin = 0; spin < 64; spin++) {}
        if (mg_time_monotonic_ns() > until) return false;
    }
    return true;
}

/* The interned strings' table, read alongside the app, holds what this thread interns meanwhile. */
static void MG_HOSTCB race_roots(void *unused)
{
    (void)unused;
    mg_dvm_self();
    while (!mg_atomic_cas(&racing_stop, 0, 0)) {
        mg_jobj *s;
        /* (Garbage, as the app makes: where this thread stops for the collections.) */
        if (!mg_dvm_new_array("[Ljava/lang/Object;", 4)) { interning_ok = false; break; }
        if (interned_n < INTERNED) {
            s = intern_named((u32)interned_n);
            if (!s) { interning_ok = false; break; }
            interned[interned_n] = s;
            mg_atomic_add(&interned_n, 1);
        }
    }
}

/*
 * An object older than the collection goes from the chain's end into the static holder, by the runtime's store or by the
 * code's sput-object, once the collector has read the class's statics (the chain's head marked) and before it has followed
 * the chain to its end; then the end's slot is cleared. Only the barrier on statics keeps it then: the second stop reads
 * again the classes it noted. Raced: still unmarked once out of the chain. Lost: freed by the collection.
 */
static void test_roots_alongside(int rounds)
{
    mg_thread *t, *watcher;
    i32 i, bad = 0;
    int round;
    mg_dvm_gc_set_alongside(true);
    CHECK(make_chain());
    scrub_stack();
    if (!chain_head) return;
    watcher = mg_thread_start(watch_head, chain_head, 64 * 1024, "head watcher");
    CHECK(watcher != NULL);
    if (!watcher) return;
    t = mg_thread_start(race_roots, NULL, 256 * 1024, "roots racer");
    CHECK(t != NULL);
    if (!t) {
        mg_atomic_xchg(&head_watch_stop, 1);
        mg_thread_join(watcher);
        return;
    }
    for (round = 0; round < rounds && !lost_moved; round++) {
        bool by_code = (round & 1) != 0;
        i32 gen = mg_atomic_cas(&head_gen, 0, 0);
        CHECK(mg_dvm_gc("allocation", NULL));
        /* The collection's first stop clears the marks; its reading of the classes marks the head again. */
        if (head_marked_wait(gen) && !moved_marked()) {
            u64 t0 = mg_time_monotonic_ns();
            bool moved = move_in(by_code), raced;
            move_ns[by_code] += mg_time_monotonic_ns() - t0;
            tried[by_code]++;
            scrub_stack();
            CHECK(moved);
            raced = moved && !moved_marked();
            scrub_stack();
            if (raced) {
                if (by_code) raced_by_code++;
                else raced_by_static++;
            }
        }
        mg_dvm_gc_alongside_wait();
        if (!moved_alive()) lost_moved++;
        else CHECK(move_out());
        scrub_stack();
    }
    mg_atomic_xchg(&racing_stop, 1);
    mg_thread_join(t);
    mg_atomic_xchg(&head_watch_stop, 1);
    mg_thread_join(watcher);
    CHECK(lost_moved == 0);
    if (!lost_moved) {
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
        CHECK(holder_valid());
    }
    CHECK(raced_by_static > 0 && raced_by_code > 0);
    CHECK(interning_ok);
    CHECK(interned_n > 4096);
    for (i = 0; i < interned_n; i++)
        if (intern_named((u32)i) != interned[i]) bad++;
    CHECK(bad == 0);
    printf("roots alongside: interned=%d lost=%d raced=%u/%u lost_moved=%u tried=%u/%u move_us=%.1f/%.1f\n", (int)interned_n, (int)bad,
           raced_by_static, raced_by_code, lost_moved, tried[0], tried[1], tried[0] ? (double)move_ns[0] / tried[0] / 1e3 : 0.0,
           tried[1] ? (double)move_ns[1] / tried[1] / 1e3 : 0.0);
}

/*
 * A large array (over 2 KB: the C heap's memory) and its own chain to an older object. The second stop no longer follows
 * every marked large object again, only those the barrier noted: the object goes from the chain's end into the array once
 * the collector has followed the array (its last element, reachable through it alone, marked) and before it has followed
 * the chain to its end; then the end's slot is cleared. Only the barrier keeps it then.
 */
enum { LARGE_SLOTS = 1024 };
static mg_jobj *large_array, *large_head, *large_end, *large_sentinel;
static u32 large_raced, large_tried, large_lost;

static MG_NOINLINE mg_jobj *large_moved(void) { return large_array->u.oarr.v[1] ? large_array->u.oarr.v[1] : large_end->u.oarr.v[0]; }
static MG_NOINLINE bool large_moved_marked(void) { return mg_dvm_gc_marked(large_moved()); }
static MG_NOINLINE bool large_moved_alive(void) { return moved_valid(large_moved()); }

static MG_NOINLINE bool large_move_in(void)
{
    mg_jobj *o = large_end->u.oarr.v[0];
    if (!moved_valid(o)) return false;
    mg_dvm_ref_store(&large_array->u.oarr.v[1], o);
    mg_dvm_ref_store(&large_end->u.oarr.v[0], NULL);
    return true;
}

static MG_NOINLINE bool large_move_out(void)
{
    mg_jobj *o = large_array->u.oarr.v[1];
    if (!o) return true;
    if (!moved_valid(o)) return false;
    mg_dvm_ref_store(&large_end->u.oarr.v[0], o);
    mg_dvm_ref_store(&large_array->u.oarr.v[1], NULL);
    return true;
}

static MG_NOINLINE bool make_large(void)
{
    mg_jobj *o = mg_dvm_new_array("[Ljava/lang/Object;", 4), *node;
    u32 i;
    if (!o) return false;
    mg_dvm_ref_store(&o->u.oarr.v[1], o);
    node = large_end = mg_dvm_new_array("[Ljava/lang/Object;", 1);
    if (!node) return false;
    mg_dvm_ref_store(&node->u.oarr.v[0], o);
    for (i = 0; i < CHAIN; i++) {
        mg_jobj *n = mg_dvm_new_array("[Ljava/lang/Object;", 1);
        if (!n) return false;
        mg_dvm_ref_store(&n->u.oarr.v[0], node);
        node = n;
    }
    large_head = node;
    large_array = mg_dvm_new_array("[Ljava/lang/Object;", LARGE_SLOTS);
    large_sentinel = mg_dvm_new_array("[Ljava/lang/Object;", 1);
    if (!large_array || !large_sentinel) return false;
    mg_dvm_ref_store(&large_array->u.oarr.v[LARGE_SLOTS - 1], large_sentinel);
    /* (The array's root after the chain's: pushed last at the first stop, it is followed first, the chain after.) */
    mg_dvm_add_root(&large_head);
    mg_dvm_add_root(&large_array);
    return true;
}

static void test_large_alongside(int rounds)
{
    mg_thread *watcher;
    int round;
    mg_dvm_gc_set_alongside(true);
    CHECK(make_large());
    scrub_stack();
    if (!large_sentinel) return;
    CHECK(large_array->u.oarr.len * sizeof(mg_jobj *) > 2048);
    mg_atomic_xchg(&head_watch_stop, 0);
    watcher = mg_thread_start(watch_head, large_sentinel, 64 * 1024, "large watcher");
    CHECK(watcher != NULL);
    if (!watcher) return;
    for (round = 0; round < rounds && !large_lost; round++) {
        i32 gen = mg_atomic_cas(&head_gen, 0, 0);
        CHECK(mg_dvm_gc("allocation", NULL));
        if (head_marked_wait(gen) && !large_moved_marked()) {
            bool moved = large_move_in();
            large_tried++;
            scrub_stack();
            CHECK(moved);
            if (moved && !large_moved_marked()) large_raced++;
            scrub_stack();
        }
        mg_dvm_gc_alongside_wait();
        if (!large_moved_alive()) large_lost++;
        else CHECK(large_move_out());
        scrub_stack();
    }
    mg_atomic_xchg(&head_watch_stop, 1);
    mg_thread_join(watcher);
    CHECK(large_lost == 0);
    CHECK(large_raced > 0);
    printf("large alongside: raced=%u tried=%u lost=%u rounds=%d\n", large_raced, large_tried, large_lost, round);
}

/*
 * The sweep alongside the app: threads make objects all the while, each kept in a slot of its own whose tag it holds, and
 * check each before they replace it. A cell made in a block the sweep has not reached yet, taken for dead, is poisoned or
 * handed out again: its slot's object is then not what was put there.
 */
enum { SWEEP_THREADS = 3, SWEEP_SLOTS = 24000 };
static mg_jobj *sweep_kept, *sweep_tags;
static volatile i32 sweep_stop;
static u32 sweep_made[SWEEP_THREADS], sweep_bad[SWEEP_THREADS];

static u32 sweep_length(u32 slot) { return 2 + slot % 29; }

static bool sweep_valid(mg_jobj *node, u32 slot)
{
    return node && node->kind == MG_J_OBJ_ARRAY && node->u.oarr.len == sweep_length(slot) && node->u.oarr.v[0] == node &&
           node->u.oarr.v[1] == sweep_tags->u.oarr.v[slot];
}

static void MG_HOSTCB sweep_maker(void *arg)
{
    u32 w = (u32)(size_t)arg, slot, pass = 0;
    mg_dvm_self();
    while (!mg_atomic_cas(&sweep_stop, 0, 0)) {
        for (slot = w; slot < SWEEP_SLOTS; slot += SWEEP_THREADS) {
            mg_jobj *old = sweep_kept->u.oarr.v[slot], *node;
            if (old && !sweep_valid(old, slot)) sweep_bad[w]++;
            if ((slot / SWEEP_THREADS + pass) % 3) continue;
            node = mg_dvm_new_array("[Ljava/lang/Object;", (i32)sweep_length(slot));
            if (!node) { sweep_bad[w]++; return; }
            mg_dvm_ref_store(&node->u.oarr.v[0], node);
            mg_dvm_ref_store(&node->u.oarr.v[1], sweep_tags->u.oarr.v[slot]);
            mg_dvm_ref_store(&sweep_kept->u.oarr.v[slot], node);
            sweep_made[w]++;
            /* And as much again dying young, for the sweep to free. */
            if (!mg_dvm_new_array("[Ljava/lang/Object;", (i32)(2 + (slot * 7 + pass) % 40))) { sweep_bad[w]++; return; }
        }
        pass++;
    }
}

static void test_sweep_alongside(int rounds)
{
    mg_thread *threads[SWEEP_THREADS];
    u32 i, made = 0, bad = 0;
    int round;
    sweep_kept = mg_dvm_new_array("[Ljava/lang/Object;", SWEEP_SLOTS);
    sweep_tags = mg_dvm_new_array("[Ljava/lang/Object;", SWEEP_SLOTS);
    CHECK(sweep_kept && sweep_tags);
    if (!sweep_kept || !sweep_tags) return;
    mg_dvm_add_root(&sweep_kept);
    mg_dvm_add_root(&sweep_tags);
    for (i = 0; i < SWEEP_SLOTS; i++) {
        mg_jobj *tag = mg_dvm_alloc_object(g_dvm.c_object);
        CHECK(tag != NULL);
        if (!tag) return;
        mg_dvm_ref_store(&sweep_tags->u.oarr.v[i], tag);
    }
    mg_dvm_gc_set_alongside(true);
    sweep_stop = 0;
    for (i = 0; i < SWEEP_THREADS; i++) {
        threads[i] = mg_thread_start(sweep_maker, (void *)(size_t)i, 256 * 1024, "sweep maker");
        CHECK(threads[i] != NULL);
    }
    for (round = 0; round < rounds; round++) {
        /* Freed cells handed out again, and, every other round, poisoned instead. */
        mg_dvm_gc_set_poison(round & 1);
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
    }
    mg_atomic_xchg(&sweep_stop, 1);
    for (i = 0; i < SWEEP_THREADS; i++)
        if (threads[i]) mg_thread_join(threads[i]);
    for (i = 0; i < SWEEP_SLOTS; i++)
        if (sweep_kept->u.oarr.v[i] && !sweep_valid(sweep_kept->u.oarr.v[i], i)) bad++;
    for (i = 0; i < SWEEP_THREADS; i++) {
        made += sweep_made[i];
        bad += sweep_bad[i];
    }
    CHECK(bad == 0);
    CHECK(made > 0);
    printf("sweep alongside: rounds=%d made=%u bad=%u\n", rounds, (unsigned)made, (unsigned)bad);
    mg_dvm_gc_set_poison(true);
}

static void MG_HOSTCB mutate(void *unused)
{
    int i;
    (void)unused;
    mg_dvm_self();
    while (!mg_atomic_cas(&mutator_stop, 0, 0)) {
        for (i = 0; i < 60000; i += 1000)
            mg_dvm_ref_store(&live->u.oarr.v[i]->u.oarr.v[2], live->u.oarr.v[(i + 1) % 60000]);
        mg_sleep_ns(1000000);
    }
}

/*
 * Many of the runtime's threads waiting, as an app's pools do: how long stopping them all takes. Four in five wait in
 * Object.wait, held where they wait (mg_dvm_gc_blocking); the rest on a host condition, stopped by a signal.
 */
#define STOPS_THREADS 200
#define STOPS_ROUNDS 40
static mg_lock stops_lock;
static mg_cond stops_cond;
static mg_jobj *stops_object;
static volatile i32 stops_quit, stops_ready;

static void MG_HOSTCB stops_waiter(void *java)
{
    mg_dvm_self();
    if (java) {
        mg_dvm_monitor_enter(stops_object);
        mg_atomic_add(&stops_ready, 1);
        while (!stops_quit) mg_dvm_monitor_wait(stops_object, 0);
        mg_dvm_monitor_exit(stops_object);
        return;
    }
    mg_lock_acquire(&stops_lock);
    mg_atomic_add(&stops_ready, 1);
    while (!stops_quit) mg_cond_wait(&stops_cond, &stops_lock);
    mg_lock_release(&stops_lock);
}

static int ns_order(const void *a, const void *b)
{
    u64 x = *(const u64 *)a, y = *(const u64 *)b;
    return x < y ? -1 : x > y;
}

static void test_stops(void)
{
    mg_thread *threads[STOPS_THREADS];
    u64 stop[STOPS_ROUNDS], pause[STOPS_ROUNDS], asked[STOPS_ROUNDS], resume[STOPS_ROUNDS];
    mg_dvm_gc_result result;
    u32 fewest = ~0u, most_held = 0, java = 0;
    int i, started = 0;
    mg_lock_init(&stops_lock);
    mg_cond_init(&stops_cond);
    stops_object = mg_dvm_alloc_object(g_dvm.c_object);
    CHECK(stops_object != NULL);
    if (!stops_object) return;
    mg_dvm_add_root(&stops_object);
    for (i = 0; i < STOPS_THREADS; i++) {
        bool in_java = i % 5 != 0;
        threads[i] = mg_thread_start(stops_waiter, in_java ? (void *)1 : NULL, 64 * 1024, "stops waiter");
        if (threads[i]) started++;
        if (threads[i] && in_java) java++;
    }
    CHECK(started == STOPS_THREADS);
    while (mg_atomic_cas(&stops_ready, 0, 0) < started) mg_sleep_ns(1000000);
    mg_dvm_gc_set_alongside(false);
    for (i = 0; i < STOPS_ROUNDS; i++) {
        CHECK(mg_dvm_gc("stops", &result));
        stop[i] = result.stop_ns;
        pause[i] = result.stop_ns + result.mark_ns;
        asked[i] = result.to_stop_ns;
        resume[i] = result.resume_ns;
        /* (From the first ask to the last stop, by the threads' own clocks: never more than the stop's whole.) */
        CHECK(result.to_stop_ns > 0 && result.to_stop_ns <= result.stop_ns);
        CHECK(result.resume_ns > 0 && result.resume_ns <= result.mark_ns);
        CHECK(result.threads_held <= result.threads_stopped);
        if (result.threads_stopped < fewest) fewest = result.threads_stopped;
        if (result.threads_held > most_held) most_held = result.threads_held;
    }
    CHECK(fewest >= STOPS_THREADS);
    /* (Every one in Object.wait held, not stopped, once they all wait.) */
    CHECK(most_held >= java);
    mg_lock_acquire(&stops_lock);
    stops_quit = 1;
    mg_cond_broadcast(&stops_cond);
    mg_lock_release(&stops_lock);
    mg_dvm_monitor_enter(stops_object);
    mg_dvm_monitor_notify(stops_object, true);
    mg_dvm_monitor_exit(stops_object);
    for (i = 0; i < STOPS_THREADS; i++)
        if (threads[i]) mg_thread_join(threads[i]);
    qsort(stop, STOPS_ROUNDS, sizeof(u64), ns_order);
    qsort(pause, STOPS_ROUNDS, sizeof(u64), ns_order);
    qsort(asked, STOPS_ROUNDS, sizeof(u64), ns_order);
    qsort(resume, STOPS_ROUNDS, sizeof(u64), ns_order);
    printf("stops: threads=%u held=%u to stop median=%.3f p90=%.3f max=%.3f ms; pause median=%.3f max=%.3f ms; asked to the last stopped "
           "median=%.3f max=%.3f ms; resume median=%.3f max=%.3f ms\n", (unsigned)fewest, (unsigned)most_held,
           stop[STOPS_ROUNDS / 2] / 1e6, stop[STOPS_ROUNDS * 9 / 10] / 1e6, stop[STOPS_ROUNDS - 1] / 1e6,
           pause[STOPS_ROUNDS / 2] / 1e6, pause[STOPS_ROUNDS - 1] / 1e6, asked[STOPS_ROUNDS / 2] / 1e6, asked[STOPS_ROUNDS - 1] / 1e6,
           resume[STOPS_ROUNDS / 2] / 1e6, resume[STOPS_ROUNDS - 1] / 1e6);
    mg_dvm_gc_set_alongside(true);
}

/*
 * Threads that keep what they made only in their own registers and C stack while they wait a millisecond at a time --
 * in Object.wait, in a guest thread's futex wait (mg_gwait) or in its wait for I/O (mg_fd_wait_locked) -- collected
 * meanwhile, each collection holding them where they wait (mg_dvm_gc_blocking) or as they come out of the wait: nothing
 * they hold freed (the poison would show it) or moved.
 */
#define SAFE_THREADS 18
static mg_jobj *safe_object;
static volatile i32 safe_quit, safe_bad, safe_waits, safe_ready, safe_word;

static MG_NOINLINE mg_jobj *safe_made(void)
{
    mg_jobj *a = mg_dvm_new_array("[Ljava/lang/Object;", 3), *b = mg_dvm_alloc_object(g_dvm.c_object);
    if (!a || !b) return NULL;
    mg_dvm_ref_store(&a->u.oarr.v[0], a);
    mg_dvm_ref_store(&a->u.oarr.v[1], b);
    return a;
}

static MG_NOINLINE bool safe_intact(mg_jobj *a)
{
    mg_jobj *b;
    if (!a || a->kind != MG_J_OBJ_ARRAY || a->u.oarr.len != 3 || a->u.oarr.v[0] != a) return false;
    b = a->u.oarr.v[1];
    return b && b->kind == MG_J_OBJECT && mg_dvm_class_of(b) == g_dvm.c_object;
}

static void MG_HOSTCB safe_waiter(void *how)
{
    mg_dvm_thread *self = mg_dvm_self();
    mg_dvm_reg *old_sp = self->sp;
    bool ready = false;
    if (how == NULL) {
        /* Keep a deep synthetic frame span so skipping its scan has a measurable cost without running Java on this thread. */
        self->sp = self->stack + DVM_STACK_FIRST_WORDS / 4;
    }
    while (!mg_atomic_cas(&safe_quit, 0, 0)) {
        mg_jobj *a = safe_made(), *c = safe_made();
        if (how == NULL) {
            self->stack[0] = (mg_dvm_reg)(mg_addr)a;
            self->stack[1] = (mg_dvm_reg)(mg_addr)c;
            a = c = NULL;
            scrub_stack();
            if (!ready) {
                ready = true;
                mg_atomic_add(&safe_ready, 1);
            }
            mg_dvm_monitor_enter(safe_object);
            mg_dvm_monitor_wait(safe_object, 60000);
            mg_dvm_monitor_exit(safe_object);
            a = (mg_jobj *)(mg_addr)self->stack[0];
            c = (mg_jobj *)(mg_addr)self->stack[1];
        } else if (how == (void *)1) {
            if (!ready) {
                ready = true;
                mg_atomic_add(&safe_ready, 1);
            }
            mg_gwait(&safe_word, 0, 1000000ull);
        } else if (how == (void *)2) {
            if (!ready) {
                ready = true;
                mg_atomic_add(&safe_ready, 1);
            }
            mg_fd_lock();
            mg_fd_wait_locked(1000000ull);
            mg_fd_unlock();
        }
        if (!safe_intact(a) || !safe_intact(c)) mg_atomic_add(&safe_bad, 1);
        mg_atomic_add(&safe_waits, 1);
    }
    self->sp = old_sp;
}

static void test_safe(int rounds)
{
    mg_thread *threads[SAFE_THREADS];
    mg_dvm_gc_result result;
    u64 held = 0, stopped = 0;
    u32 most_held = 0;
    int i, round, started = 0;
    safe_object = mg_dvm_alloc_object(g_dvm.c_object);
    CHECK(safe_object != NULL);
    if (!safe_object) return;
    mg_dvm_add_root(&safe_object);
    for (i = 0; i < SAFE_THREADS; i++) {
        threads[i] = mg_thread_start(safe_waiter, (void *)(intptr_t)(i % 3), 128 * 1024, "safe waiter");
        if (threads[i]) started++;
    }
    CHECK(started == SAFE_THREADS);
    while (mg_atomic_cas(&safe_ready, 0, 0) < started) mg_sleep_ns(1000000);
    mg_sleep_ns(10000000);
    for (round = 0; round < rounds; round++) {
        /* (Every other one alongside the threads, with its two stops.) */
        mg_dvm_gc_set_alongside(round % 2 != 0);
        if (round % 2) {
            CHECK(mg_dvm_gc("allocation", NULL));
            mg_dvm_gc_alongside_wait();
        } else {
            CHECK(mg_dvm_gc("safe", &result));
            held += result.threads_held;
            stopped += result.threads_stopped;
            if (result.threads_held > most_held) most_held = result.threads_held;
        }
    }
    mg_atomic_xchg(&safe_quit, 1);
    mg_dvm_monitor_enter(safe_object);
    CHECK(mg_dvm_monitor_notify(safe_object, true));
    mg_dvm_monitor_exit(safe_object);
    for (i = 0; i < SAFE_THREADS; i++)
        if (threads[i]) mg_thread_join(threads[i]);
    CHECK(safe_bad == 0);
    CHECK(held > 0);
    /* (More held at once than wait in Object.wait: the guest threads' waits are held too.) */
    CHECK(most_held > SAFE_THREADS / 3);
    printf("safe: %d collections, %d waits, %llu of %llu threads held where they waited (at most %u of %d at once, a third in "
           "Object.wait), %d found freed or changed\n", rounds, (int)safe_waits, (unsigned long long)held,
           (unsigned long long)stopped, (unsigned)most_held, SAFE_THREADS, (int)safe_bad);
    mg_dvm_gc_set_alongside(true);
}

static void MG_HOSTCB make_references(void *unused)
{
    const char *classes[] = {"java/lang/ref/WeakReference", "java/lang/ref/SoftReference", "java/lang/ref/PhantomReference"};
    mg_jobj *object;
    void *env = mg_jni_env();
    void **table = *(void ***)env;
    int i;
    (void)unused;
    for (i = 0; i < 3; i++) {
        mg_jvalue value;
        mg_jobj *ref = mg_dvm_alloc_object(mg_dvm_find_class(classes[i]));
        value.l = mg_dvm_alloc_object(g_dvm.c_object);
        CHECK(ref && value.l);
        CHECK(mg_dvm_set_field(ref, "referent", value));
        mg_dvm_ref_store(&references->u.oarr.v[i], ref);
    }
    {
        /* A soft reference to an array holding a soft and a weak one to the same object: all three kept while soft ones are. */
        mg_jvalue value;
        mg_jobj *outer = mg_dvm_alloc_object(mg_dvm_find_class(classes[1]));
        mg_jobj *inner = mg_dvm_alloc_object(mg_dvm_find_class(classes[1]));
        mg_jobj *weak = mg_dvm_alloc_object(mg_dvm_find_class(classes[0]));
        mg_jobj *holder = mg_dvm_new_array("[Ljava/lang/Object;", 2);
        value.l = mg_dvm_alloc_object(g_dvm.c_object);
        CHECK(outer && inner && weak && holder && value.l);
        CHECK(mg_dvm_set_field(inner, "referent", value) && mg_dvm_set_field(weak, "referent", value));
        mg_dvm_ref_store(&holder->u.oarr.v[0], inner);
        mg_dvm_ref_store(&holder->u.oarr.v[1], weak);
        value.l = holder;
        CHECK(mg_dvm_set_field(outer, "referent", value));
        mg_dvm_ref_store(&references->u.oarr.v[3], outer);
    }
    CHECK(mg_dvm_alloc_object(mg_dvm_find_class("t/WatchFinalizable")) != NULL);
    object = mg_dvm_alloc_object(g_dvm.c_object);
    jni_global = ((mg_jobj *(*)(void *, mg_jobj *))table[21])(env, object);
    CHECK(jni_global != NULL);
}

static mg_jobj *referent_of(mg_jobj *ref)
{
    mg_jvalue value;
    value.j = 0;
    CHECK(ref && mg_dvm_get_field(ref, "referent", &value));
    return value.l;
}

static mg_jobj *referent(int i) { return referent_of(references->u.oarr.v[i]); }

/* (In a frame of its own: what it reads is not left on the caller's stack for the collection before an OutOfMemoryError.) */
static MG_NOINLINE void nested_soft_kept(void)
{
    mg_jobj *holder = referent(3);
    CHECK(holder != NULL);
    if (!holder) return;
    CHECK(referent_of(holder->u.oarr.v[0]) != NULL);
    CHECK(referent_of(holder->u.oarr.v[1]) != NULL);
}

static void test_references(void)
{
    mg_thread *t;
    mg_jvalue done;
    mg_dvm_gc_result result;
    references = mg_dvm_new_array("[Ljava/lang/Object;", 4);
    mg_dvm_add_root(&references);
    t = mg_thread_start(make_references, NULL, 256 * 1024, "reference fixture");
    CHECK(t != NULL);
    if (!t) return;
    mg_thread_join(t);
    mg_dvm_gc_set_alongside(true);
    CHECK(mg_dvm_gc("allocation", NULL));
    mg_dvm_gc_alongside_wait();
    mg_dvm_gc_run_finalization();
    CHECK(referent(0) == NULL);
    CHECK(referent(1) != NULL);
    CHECK(referent(2) == NULL);
    nested_soft_kept();
    CHECK(mg_dvm_gc_census(&result));
    CHECK(result.jni_roots >= 1 && mg_dvm_gc_marked(jni_global));
    CHECK(mg_dvm_get_static("t/WatchFinalizable", "done", &done) && done.i == 1);
    CHECK(mg_dvm_gc("allocation", NULL));
    mg_dvm_gc_alongside_wait();
    mg_dvm_gc_run_finalization();
    CHECK(mg_dvm_get_static("t/WatchFinalizable", "done", &done) && done.i == 1);
    CHECK(mg_dvm_gc("out of memory", &result));
    CHECK(referent(1) == NULL);
    CHECK(referent(3) == NULL);
    {
        void *env = mg_jni_env();
        void **table = *(void ***)env;
        ((void (*)(void *, mg_jobj *))table[22])(env, jni_global);
        jni_global = NULL;
    }
}

static void benchmark(void)
{
    enum { COUNT = 60000, ROUNDS = 6 };
    mg_dvm_gc_result result;
    mg_thread *mutator;
    int i, round;
    live = mg_dvm_new_array("[Ljava/lang/Object;", COUNT);
    mg_dvm_add_root(&live);
    mg_dvm_gc_set_alongside(false);
    mg_dvm_gc_set_min_budget(128u << 20);
    for (i = 0; i < COUNT; i++) {
        mg_jobj *node = mg_dvm_new_array("[Ljava/lang/Object;", 64);
        CHECK(node != NULL);
        if (!node) return;
        mg_dvm_ref_store(&live->u.oarr.v[i], node);
        if (i) mg_dvm_ref_store(&node->u.oarr.v[0], live->u.oarr.v[i - 1]);
    }
    CHECK(mg_dvm_gc("benchmark warmup", &result));
    printf("benchmark live heap: %.3f MiB, %llu objects\n", result.live_bytes / 1048576.0, (unsigned long long)result.live_objects);
    for (round = 0; round < ROUNDS; round++) {
        CHECK(mg_dvm_gc("benchmark STW", &result));
        printf("stw round=%d pause=%.3f ms heap-lock-sweep=%.3f ms\n", round,
               (result.stop_ns + result.mark_ns) / 1e6, result.sweep_ns / 1e6);
    }
    mg_dvm_gc_set_alongside(true);
    for (round = 0; round < ROUNDS; round++) {
        for (i = 0; i < COUNT; i += 60)
            mg_dvm_ref_store(&live->u.oarr.v[i]->u.oarr.v[1], live->u.oarr.v[(i + round + 1) % COUNT]);
        CHECK(mg_dvm_gc("allocation", NULL));
        mg_dvm_gc_alongside_wait();
    }
    puts("concurrent benchmark with native reference stores while marking:");
    mutator = mg_thread_start(mutate, NULL, 256 * 1024, "benchmark writer");
    CHECK(mutator != NULL);
    if (mutator) {
        for (round = 0; round < ROUNDS; round++) {
            CHECK(mg_dvm_gc("allocation", NULL));
            mg_dvm_gc_alongside_wait();
        }
        mg_atomic_xchg(&mutator_stop, 1);
        mg_thread_join(mutator);
        for (i = 0; i < COUNT; i += 1000)
            CHECK(live->u.oarr.v[i]->u.oarr.v[2] == live->u.oarr.v[(i + 1) % COUNT]);
    }
}

int main(int argc, char **argv)
{
    /* (A second argument "roots", "large", "sweep", "stops" or "safe": that test alone, longer, for the runs with the statics' or large objects' check.) */
    bool roots_only = argc == 3 && !strcmp(argv[2], "roots"), large_only = argc == 3 && !strcmp(argv[2], "large");
    bool sweep_only = argc == 3 && !strcmp(argv[2], "sweep"), stops_only = argc == 3 && !strcmp(argv[2], "stops");
    bool safe_only = argc == 3 && !strcmp(argv[2], "safe");
    if (argc != 2 && !roots_only && !large_only && !sweep_only && !stops_only && !safe_only) return 2;
    mg_dvm_gc_set_min_budget(128u << 20);
    if (!mg_core_init() || !mg_dvm_start(NULL, 0) || !mg_dvm_add_dex_file(argv[1])) return 1;
#if !MG_HOST_WINDOWS
    CHECK(!mg_dvm_heap_watched());
#endif
    mg_dvm_gc_set_poison(true);
    if (roots_only) {
        test_roots_alongside(40);
    } else if (large_only) {
        test_large_alongside(40);
    } else if (sweep_only) {
        test_sweep_alongside(120);
    } else if (stops_only) {
        test_stops();
    } else if (safe_only) {
        test_safe(400);
    } else {
        test_references();
        test_reuse();
        test_roots_alongside(8);
        test_large_alongside(16);
        test_sweep_alongside(24);
        test_safe(60);
        benchmark();
    }
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
