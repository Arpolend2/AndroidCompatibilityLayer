#include "mg_ndk.h"

#include <stdio.h>

#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../jni/mg_jni.h"
#include "../zip/mg_zip.h"

/* =========================================================== ANativeWindow */

mg_nwindow *mg_nwindow_create(int width, int height)
{
    mg_nwindow *w = (mg_nwindow *)mg_alloc(sizeof(*w));
    w->refs = 1;
    w->width = width;
    w->height = height;
    w->format = 1;                 /* WINDOW_FORMAT_RGBA_8888 */
    return w;
}

void mg_nwindow_acquire(mg_nwindow *w) { if (w) mg_atomic_add(&w->refs, 1); }
void mg_nwindow_release(mg_nwindow *w)
{
    if (!w || mg_atomic_add(&w->refs, -1) != 0) return;
    if (w->ops && w->ops->gone) w->ops->gone(w);
    else free(w);
}

void mg_nwindow_buffer_size(const mg_nwindow *w, int *width, int *height)
{
    int sw = w->width, sh = w->height;
    if (w->ops && w->ops->size) w->ops->size(w, &sw, &sh);
    *width = w->buffer_width > 0 ? w->buffer_width : sw;
    *height = w->buffer_height > 0 ? w->buffer_height : sh;
}

bool mg_nwindow_valid(const mg_nwindow *w) { return w && (!w->ops || !w->ops->valid || w->ops->valid(w)); }

/* What Android's window answers once its surface has gone (status_t NO_INIT, -ENODEV): every question and every change refused. */
#define NW_GONE (-19)

static int g_nw_width(mg_nwindow *w) { int a, b; if (!w) return -1; if (!mg_nwindow_valid(w)) return NW_GONE; mg_nwindow_buffer_size(w, &a, &b); return a; }
static int g_nw_height(mg_nwindow *w) { int a, b; if (!w) return -1; if (!mg_nwindow_valid(w)) return NW_GONE; mg_nwindow_buffer_size(w, &a, &b); return b; }
static int g_nw_format(mg_nwindow *w) { return !w ? -1 : !mg_nwindow_valid(w) ? NW_GONE : w->format; }
/* No producer here assigns a dataspace to window buffers. */
static int g_nw_dataspace(mg_nwindow *w) { return mg_nwindow_valid(w) ? 0 /* ADATASPACE_UNKNOWN */ : -22 /* EINVAL */; }

static int g_nw_set_geometry(mg_nwindow *w, int width, int height, int format)
{
    if (!w) return -1;
    if (!mg_nwindow_valid(w)) return NW_GONE;
    /*
     * The size frames are rendered at from the next buffer on: an EGL surface made after this has it, and on a window of a
     * SurfaceView's one made before has it from its next swap on, as on Android.
     */
    w->buffer_width = width;
    w->buffer_height = height;
    if (format) w->format = format;
    return 0;
}

static int g_nw_lock(mg_nwindow *w, void *buffer, void *dirty)
{
    if (w && w->ops && w->ops->lock) return w->ops->lock(w, buffer, (i32 *)dirty);
    mg_note_once("ANativeWindow_lock: the app's whole window is drawn with OpenGL ES alone here; a software buffer is refused");
    return -1;
}
static int g_nw_unlock(mg_nwindow *w) { return w && w->ops && w->ops->unlock ? w->ops->unlock(w) : -1; }
static int g_nw_ok(mg_nwindow *w) { (void)w; return 0; }
/* (ANativeWindow_fromSurface is drivers/mg_java_ndk.c's: a driver's Surface carries its window, a SurfaceView's has one made.) */

/* ================================================================= ALooper */

#define POLL_WAKE (-1)
#define POLL_CALLBACK (-2)
#define POLL_TIMEOUT (-3)
#define POLL_ERROR (-4)

typedef struct looper_fd {
    int fd, ident, events;
    mg_addr callback;
    void *data;
} looper_fd;

typedef struct choreo_callback {
    mg_addr callback;
    void *data;
    u64 frame;
    bool wide;
    struct choreo_callback *next;
} choreo_callback;

typedef struct mg_looper {
    volatile i32 refs;
    int wake_fd;
    mg_lock lock;
    looper_fd *fds;
    int nfds, cap;
    looper_fd pending[32];
    int npending;
    choreo_callback *frames;
} mg_looper;

static MG_THREAD_LOCAL mg_looper *t_looper;
static MG_THREAD_LOCAL bool t_java_looper;     /* the thread runs a Java message loop, which polls its looper for it */

static mg_looper *g_looper_prepare(int opts)
{
    (void)opts;
    if (!t_looper) {
        mg_looper *l = (mg_looper *)mg_alloc(sizeof(*l));
        l->refs = 1;
        mg_lock_init(&l->lock);
        l->wake_fd = mg_fd_eventfd(0, 04000);      /* non-blocking */
        t_looper = l;
    }
    return t_looper;
}

/* A thread with a Java Looper has a looper for the asking; any other has one once it has prepared it. */
static mg_looper *g_looper_for_thread(void) { return t_looper || !t_java_looper ? t_looper : g_looper_prepare(0); }

void mg_looper_java_thread(void) { t_java_looper = true; }

static void g_looper_acquire(mg_looper *l) { if (l) mg_atomic_add(&l->refs, 1); }
static void g_looper_release(mg_looper *l) { if (l) mg_atomic_add(&l->refs, -1); }

static void g_looper_wake(mg_looper *l)
{
    u64 one = 1;
    if (l) mg_fd_write(l->wake_fd, &one, 8);
}

/* The Java choreographer is likewise paced at 60 Hz. This is a timer-based
 * approximation, not a notification from the display compositor. */
#define CHOREO_FRAME_NS 16666667ull

static mg_looper *g_choreo_instance(void)
{
    mg_looper *l = g_looper_for_thread();
    if (!l) mg_note_once("AChoreographer_getInstance: no looper on this thread");
    return l;
}

static void choreo_post(mg_looper *l, mg_addr callback, void *data, u64 delay_ms, bool wide)
{
    choreo_callback *entry, **p;
    u64 now, due;
    if (!l || !callback) {
        mg_warn("AChoreographer: cannot post without a choreographer and callback");
        return;
    }
    entry = (choreo_callback *)mg_alloc(sizeof(*entry));
    now = mg_time_monotonic_ns();
    if (delay_ms > (UINT64_MAX - now - CHOREO_FRAME_NS) / 1000000ull)
        delay_ms = (UINT64_MAX - now - CHOREO_FRAME_NS) / 1000000ull;
    due = now + delay_ms * 1000000ull;
    entry->frame = due + CHOREO_FRAME_NS - due % CHOREO_FRAME_NS;
    entry->callback = callback;
    entry->data = data;
    entry->wide = wide;
    mg_lock_acquire(&l->lock);
    for (p = &l->frames; *p && (*p)->frame <= entry->frame; p = &(*p)->next) { }
    entry->next = *p;
    *p = entry;
    mg_lock_release(&l->lock);
    g_looper_wake(l);
}

static void g_choreo_post(mg_looper *l, mg_addr callback, void *data) { choreo_post(l, callback, data, 0, false); }
static void g_choreo_post64(mg_looper *l, mg_addr callback, void *data) { choreo_post(l, callback, data, 0, true); }
static void g_choreo_post_delayed(mg_looper *l, mg_addr callback, void *data, glong delay)
{
    choreo_post(l, callback, data, delay > 0 ? (u64)delay : 0, false);
}
static void g_choreo_post_delayed64(mg_looper *l, mg_addr callback, void *data, u32 delay)
{
    choreo_post(l, callback, data, delay, true);
}

/* Detach the entire ready batch before calling guest code: a callback can
 * post another one without running it in this frame. */
static bool choreo_dispatch(mg_looper *l, u64 now)
{
    choreo_callback *ready, *last, *entry;
    u64 frame;
    mg_lock_acquire(&l->lock);
    ready = l->frames;
    if (!ready || ready->frame > now) {
        mg_lock_release(&l->lock);
        return false;
    }
    last = ready;
    while (last->next && last->next->frame <= now) last = last->next;
    l->frames = last->next;
    last->next = NULL;
    mg_lock_release(&l->lock);
    frame = now - now % CHOREO_FRAME_NS;
    while (ready) {
        entry = ready;
        ready = ready->next;
        if (entry->wide) MG_GFN(void (*)(i64, void *), entry->callback)((i64)frame, entry->data);
        else MG_GFN(void (*)(glong, void *), entry->callback)((glong)frame, entry->data);
        free(entry);
    }
    return true;
}

static int choreo_timeout(mg_looper *l, int timeout_ms)
{
    u64 now = mg_time_monotonic_ns(), due = 0, ms;
    mg_lock_acquire(&l->lock);
    if (l->frames) due = l->frames->frame;
    mg_lock_release(&l->lock);
    if (!due) return timeout_ms;
    ms = due <= now ? 0 : (due - now + 999999ull) / 1000000ull;
    if (ms > 2147483647ull) ms = 2147483647ull;
    return timeout_ms < 0 || ms < (u64)timeout_ms ? (int)ms : timeout_ms;
}

static int g_looper_remove_fd(mg_looper *l, int fd)
{
    int i, removed = 0;
    if (!l) return -1;
    mg_lock_acquire(&l->lock);
    for (i = 0; i < l->nfds; i++) {
        if (l->fds[i].fd == fd) {
            l->fds[i] = l->fds[--l->nfds];
            removed = 1;
            break;
        }
    }
    mg_lock_release(&l->lock);
    g_looper_wake(l);
    return removed;
}

static int g_looper_add_fd(mg_looper *l, int fd, int ident, int events, mg_addr callback, void *data)
{
    int i;
    if (!l || fd < 0) return -1;
    if (callback) ident = POLL_CALLBACK;
    else if (ident < 0) return -1;
    mg_lock_acquire(&l->lock);
    for (i = 0; i < l->nfds && l->fds[i].fd != fd; i++) { }
    if (i == l->nfds) {
        if (l->nfds == l->cap) {
            l->cap = l->cap ? l->cap * 2 : 8;
            l->fds = (looper_fd *)mg_realloc(l->fds, sizeof(looper_fd) * (size_t)l->cap);
        }
        l->nfds++;
    }
    l->fds[i].fd = fd;
    l->fds[i].ident = ident;
    l->fds[i].events = events;
    l->fds[i].callback = callback;
    l->fds[i].data = data;
    mg_lock_release(&l->lock);
    g_looper_wake(l);
    return 1;
}

static int looper_poll_once(mg_looper *l, int timeout_ms, int *out_fd, int *out_events, void **out_data)
{
    for (;;) {
        mg_pollfd pfds[65];
        looper_fd snapshot[64];
        int n, i, hits;
        bool woke = false, called = false;
        if (l->npending) {
            looper_fd p = l->pending[0];
            memmove(&l->pending[0], &l->pending[1], sizeof(looper_fd) * (size_t)--l->npending);
            if (out_fd) *out_fd = p.fd;
            if (out_events) *out_events = p.events;
            if (out_data) *out_data = p.data;
            return p.ident;
        }
        mg_lock_acquire(&l->lock);
        n = l->nfds > 64 ? 64 : l->nfds;
        memcpy(snapshot, l->fds, sizeof(looper_fd) * (size_t)n);
        mg_lock_release(&l->lock);
        pfds[0].fd = l->wake_fd;
        pfds[0].events = MG_POLLIN;
        for (i = 0; i < n; i++) {
            pfds[i + 1].fd = snapshot[i].fd;
            /* ALOOPER_EVENT_INPUT 1, OUTPUT 2 -> POLLIN 1, POLLOUT 4 */
            pfds[i + 1].events = (i16)(((snapshot[i].events & 1) ? MG_POLLIN : 0) | ((snapshot[i].events & 2) ? MG_POLLOUT : 0));
        }
        hits = mg_fd_poll(pfds, n + 1, choreo_timeout(l, timeout_ms));
        if (hits < 0) return POLL_ERROR;
        if (hits == 0) {
            if (choreo_dispatch(l, mg_time_monotonic_ns())) return POLL_CALLBACK;
            return POLL_TIMEOUT;
        }
        if (pfds[0].revents) {
            u64 drain;
            mg_fd_read(l->wake_fd, &drain, 8);
            woke = true;
        }
        for (i = 0; i < n; i++) {
            int re = pfds[i + 1].revents, events;
            if (!re) continue;
            events = ((re & MG_POLLIN) ? 1 : 0) | ((re & MG_POLLOUT) ? 2 : 0) | ((re & MG_POLLERR) ? 4 : 0) | ((re & MG_POLLHUP) ? 8 : 0) | ((re & 0x20) ? 16 : 0);
            if (snapshot[i].callback) {
                called = true;
                if (!MG_GFN(int (*)(int, int, void *), snapshot[i].callback)(snapshot[i].fd, events, snapshot[i].data)) g_looper_remove_fd(l, snapshot[i].fd);
            } else if (l->npending < (int)MG_COUNT(l->pending)) {
                l->pending[l->npending] = snapshot[i];
                l->pending[l->npending].events = events;
                l->npending++;
            }
        }
        if (l->npending) continue;
        if (called) return POLL_CALLBACK;
        if (woke) return POLL_WAKE;
        /* Something changed that was not for us (a removed descriptor): wait again, without starting the clock over forever. */
        if (timeout_ms > 0) return POLL_TIMEOUT;
    }
}

static int g_looper_poll_once(int timeout_ms, int *out_fd, int *out_events, void **out_data)
{
    mg_looper *l = t_looper;
    if (!l) return POLL_ERROR;
    return looper_poll_once(l, timeout_ms, out_fd, out_events, out_data);
}

static int g_looper_poll_all(int timeout_ms, int *out_fd, int *out_events, void **out_data)
{
    mg_looper *l = t_looper;
    int r;
    if (!l) return POLL_ERROR;
    r = looper_poll_once(l, timeout_ms, out_fd, out_events, out_data);
    while (r == POLL_CALLBACK) r = looper_poll_once(l, 0, out_fd, out_events, out_data);
    return r;
}

int mg_looper_add_fd(void *looper, int fd, int ident, int events, mg_addr callback, void *data)
{
    return g_looper_add_fd((mg_looper *)looper, fd, ident, events, callback, data);
}

int mg_looper_remove_fd(void *looper, int fd) { return g_looper_remove_fd((mg_looper *)looper, fd); }

bool mg_looper_poll_thread(void)
{
    if (!t_looper) return false;
    /* Callbacks of what is ready, and no waiting. A descriptor added without a callback has nobody to be reported to on such a thread. */
    while (g_looper_poll_all(0, NULL, NULL, NULL) >= 0) { }
    return true;
}

/* ============================================================= AInputQueue */

#define MAX_POINTERS MG_INPUT_POINTERS
#define EV_KEY 1
#define EV_MOTION 2
enum { INPUT_KEYBOARD = 0x101, INPUT_TOUCHSCREEN = 0x1002, INPUT_MOUSE = 0x2002 };
enum { HOVER_MOVE = 7, SCROLL = 8, HOVER_ENTER = 9, HOVER_EXIT = 10 };

typedef struct g_input_event {
    int type;
    i64 event_time, down_time;         /* nanoseconds, the monotonic clock */
    int action, flags, meta, source;
    int keycode, repeat;
    int pointer_count;
    int ids[MAX_POINTERS];
    float xs[MAX_POINTERS], ys[MAX_POINTERS];
    float vscroll, hscroll;
    bool full;
    int device, scancode, button_state, action_button, edge_flags;
    int tools[MAX_POINTERS];
    float axes[MAX_POINTERS][MG_INPUT_AXES];
} g_input_event;

struct mg_input_queue {
    mg_lock lock;
    int event_fd;
    g_input_event *events[256];
    int head, count;
    /* the fingers that are down */
    int pointer_count;
    int ids[MAX_POINTERS];
    float xs[MAX_POINTERS], ys[MAX_POINTERS];
    i64 down_time;
    bool hovering;
    float hover_x, hover_y;
    int hover_meta;
    void (*unhandled_key)(void *ctx, int keycode, bool down);
    void *unhandled_key_ctx;
};

mg_input_queue *mg_input_queue_create(void)
{
    mg_input_queue *q = (mg_input_queue *)mg_alloc(sizeof(*q));
    mg_lock_init(&q->lock);
    /*
     * A semaphore eventfd: readable exactly while events are queued. Its
     * count and the queue's change together, under the queue's lock. Apart,
     * an event taken between being queued and being counted leaves the
     * descriptor readable with nothing behind it, for good -- and an app
     * that polls without waiting then never leaves its event loop to draw.
     */
    q->event_fd = mg_fd_eventfd(0, 1 | 04000);
    return q;
}

void mg_input_queue_destroy(mg_input_queue *q)
{
    int i;
    if (!q) return;
    mg_lock_acquire(&q->lock);
    for (i = 0; i < q->count; i++)
        free(q->events[(q->head + i) % (int)MG_COUNT(q->events)]);
    q->count = 0;
    if (q->event_fd >= 0) mg_fd_close(q->event_fd);
    q->event_fd = -1;
    mg_lock_release(&q->lock);
    free(q);
}

void mg_input_queue_on_unhandled_key(mg_input_queue *q, void (*fn)(void *ctx, int keycode, bool down), void *ctx)
{
    if (!q) return;
    mg_lock_acquire(&q->lock);
    q->unhandled_key = fn;
    q->unhandled_key_ctx = ctx;
    mg_lock_release(&q->lock);
}

/* Called with the queue's lock held; the event is the queue's from here, or freed. */
static bool queue_push_locked(mg_input_queue *q, g_input_event *e)
{
    u64 one = 1;
    if (q->count == (int)MG_COUNT(q->events)) {
        /* An app that has stopped taking its input: the newest is what goes, and it is said once. */
        mg_note_once("input: the app's queue is full (%d events not taken); new ones are dropped", q->count);
        free(e);
        return false;
    }
    q->events[(q->head + q->count) % (int)MG_COUNT(q->events)] = e;
    q->count++;
    mg_fd_write(q->event_fd, &one, 8);
    return true;
}

void mg_input_queue_touch(mg_input_queue *q, int phase, int pointer_id, float x, float y)
{
    g_input_event *e;
    int i, index = -1, action;
    i64 now = (i64)mg_time_monotonic_ns();
    if (!q) return;
    mg_lock_acquire(&q->lock);
    for (i = 0; i < q->pointer_count; i++)
        if (q->ids[i] == pointer_id) index = i;
    if (phase == 0) {
        if (index < 0) {
            if (q->pointer_count == MAX_POINTERS) {
                mg_lock_release(&q->lock);
                return;
            }
            index = q->pointer_count++;
            q->ids[index] = pointer_id;
        }
        if (q->pointer_count == 1) q->down_time = now;
    } else if (index < 0) {
        mg_lock_release(&q->lock);
        return;
    }
    q->xs[index] = x;
    q->ys[index] = y;
    /* ACTION_DOWN 0, UP 1, MOVE 2, CANCEL 3, POINTER_DOWN 5, POINTER_UP 6; the pointer's index goes in bits 8-15. */
    if (phase == 0) action = q->pointer_count == 1 ? 0 : (5 | (index << 8));
    else if (phase == 1) action = 2;
    else if (phase == 2) action = q->pointer_count == 1 ? 1 : (6 | (index << 8));
    else action = 3;
    if (action == 2 && q->count) {
        /*
         * A move while the move before it has not been taken yet: that one
         * is brought up to date instead (Android batches them the same way).
         * A screen reports each finger a hundred times a second, an app looks
         * once a frame, and only where the fingers are now matters to it.
         */
        g_input_event *last = q->events[(q->head + q->count - 1) % (int)MG_COUNT(q->events)];
        if (last->type == EV_MOTION && last->action == 2 && last->pointer_count == q->pointer_count) {
            last->event_time = now;
            memcpy(last->xs, q->xs, sizeof(q->xs));
            memcpy(last->ys, q->ys, sizeof(q->ys));
            mg_lock_release(&q->lock);
            return;
        }
    }
    e = (g_input_event *)mg_alloc(sizeof(*e));
    memset(e, 0, sizeof(*e));
    e->type = EV_MOTION;
    e->source = INPUT_TOUCHSCREEN;
    e->event_time = now;
    e->down_time = q->down_time;
    e->action = action;
    e->pointer_count = q->pointer_count;
    memcpy(e->ids, q->ids, sizeof(q->ids));
    memcpy(e->xs, q->xs, sizeof(q->xs));
    memcpy(e->ys, q->ys, sizeof(q->ys));
    if (phase == 2) {
        for (i = index; i + 1 < q->pointer_count; i++) {
            q->ids[i] = q->ids[i + 1];
            q->xs[i] = q->xs[i + 1];
            q->ys[i] = q->ys[i + 1];
        }
        q->pointer_count--;
    } else if (phase == 3) {
        q->pointer_count = 0;
    }
    queue_push_locked(q, e);
    mg_lock_release(&q->lock);
}

void mg_input_queue_key(mg_input_queue *q, int keycode, bool down)
{
    g_input_event *e;
    if (!q) return;
    e = (g_input_event *)mg_alloc(sizeof(*e));
    memset(e, 0, sizeof(*e));
    e->type = EV_KEY;
    e->source = INPUT_KEYBOARD;
    e->event_time = e->down_time = (i64)mg_time_monotonic_ns();
    e->action = down ? 0 : 1;
    e->keycode = keycode;
    mg_lock_acquire(&q->lock);
    queue_push_locked(q, e);
    mg_lock_release(&q->lock);
}

void mg_input_queue_event(mg_input_queue *q, const mg_input_desc *d)
{
    g_input_event *e;
    int i, n;
    i64 now = (i64)mg_time_monotonic_ns(), down_ago;
    if (!q || !d) return;
    n = d->key ? 0 : d->pointer_count;
    if (n < 0 || n > MAX_POINTERS || (!d->key && n == 0)) return;
    mg_lock_acquire(&q->lock);
    if (!d->key && (d->action & 0xff) == 2 && q->count) {
        g_input_event *last = q->events[(q->head + q->count - 1) % (int)MG_COUNT(q->events)];
        bool same = last->type == EV_MOTION && last->full && (last->action & 0xff) == 2 &&
                    last->source == d->source && last->device == d->device &&
                    last->pointer_count == n && last->button_state == d->button_state &&
                    last->meta == d->meta && last->flags == d->flags;
        for (i = 0; same && i < n; i++)
            same = last->ids[i] == d->ids[i] && last->tools[i] == d->tools[i];
        if (same) {
            last->event_time = now;
            last->action = d->action;
            last->action_button = d->action_button;
            last->edge_flags = d->edge_flags;
            for (i = 0; i < n; i++) {
                memcpy(last->axes[i], d->axes[i], sizeof(last->axes[i]));
                last->xs[i] = d->axes[i][0];
                last->ys[i] = d->axes[i][1];
            }
            mg_lock_release(&q->lock);
            return;
        }
    }
    e = (g_input_event *)mg_alloc(sizeof(*e));
    memset(e, 0, sizeof(*e));
    e->type = d->key ? EV_KEY : EV_MOTION;
    e->full = true;
    e->event_time = now;
    down_ago = d->down_ago_ns > 0 ? d->down_ago_ns : 0;
    if (down_ago > now) down_ago = now;
    e->down_time = now - down_ago;
    e->action = d->action;
    e->flags = d->flags;
    e->meta = d->meta;
    e->source = d->source;
    e->device = d->device;
    e->keycode = d->keycode;
    e->scancode = d->scancode;
    e->repeat = d->repeat;
    e->button_state = d->button_state;
    e->action_button = d->action_button;
    e->edge_flags = d->edge_flags;
    e->pointer_count = n;
    for (i = 0; i < n; i++) {
        e->ids[i] = d->ids[i];
        e->tools[i] = d->tools[i];
        memcpy(e->axes[i], d->axes[i], sizeof(e->axes[i]));
        e->xs[i] = d->axes[i][0];
        e->ys[i] = d->axes[i][1];
    }
    queue_push_locked(q, e);
    mg_lock_release(&q->lock);
}

static bool queue_mouse_locked(mg_input_queue *q, int action, float x, float y,
                               float vertical, float horizontal, int meta, i64 when)
{
    g_input_event *e = (g_input_event *)mg_alloc(sizeof(*e));
    memset(e, 0, sizeof(*e));
    e->type = EV_MOTION;
    e->source = INPUT_MOUSE;
    e->action = action;
    e->meta = meta;
    e->event_time = e->down_time = when;
    e->pointer_count = 1;
    e->xs[0] = x;
    e->ys[0] = y;
    e->vscroll = vertical;
    e->hscroll = horizontal;
    return queue_push_locked(q, e);
}

void mg_input_queue_scroll(mg_input_queue *q, float x, float y, float vertical, float horizontal, int meta)
{
    if (!q) return;
    mg_lock_acquire(&q->lock);
    queue_mouse_locked(q, SCROLL, x, y, vertical, horizontal, meta, (i64)mg_time_monotonic_ns());
    mg_lock_release(&q->lock);
    mg_note_once("ACL input: queued native mouse motion");
}

void mg_input_queue_hover(mg_input_queue *q, bool leaving, float x, float y, int meta)
{
    i64 now;
    if (!q) return;
    mg_lock_acquire(&q->lock);
    now = (i64)mg_time_monotonic_ns();
    if (leaving) {
        if (q->hovering) queue_mouse_locked(q, HOVER_EXIT, x, y, 0, 0, meta, now);
        q->hovering = false;
    } else {
        if (!q->hovering) q->hovering = queue_mouse_locked(q, HOVER_ENTER, x, y, 0, 0, meta, now);
        if (q->hovering) {
            q->hover_x = x;
            q->hover_y = y;
            q->hover_meta = meta;
            queue_mouse_locked(q, HOVER_MOVE, x, y, 0, 0, meta, now);
        }
    }
    mg_lock_release(&q->lock);
    if (!leaving) mg_note_once("ACL input: queued native mouse motion");
}

void mg_input_queue_end_hover(mg_input_queue *q)
{
    if (!q) return;
    mg_lock_acquire(&q->lock);
    if (q->hovering) {
        queue_mouse_locked(q, HOVER_EXIT, q->hover_x, q->hover_y, 0, 0, q->hover_meta,
                           (i64)mg_time_monotonic_ns());
        q->hovering = false;
    }
    mg_lock_release(&q->lock);
}

static void g_iq_attach(mg_input_queue *q, mg_looper *l, int ident, mg_addr callback, void *data)
{
    if (q && l) g_looper_add_fd(l, q->event_fd, ident, 1, callback, data);
}
static void g_iq_detach(mg_input_queue *q)
{
    if (q && t_looper) g_looper_remove_fd(t_looper, q->event_fd);
}
static int g_iq_has_events(mg_input_queue *q) { return q ? (q->count > 0) : -1; }

static int g_iq_get_event(mg_input_queue *q, g_input_event **out)
{
    g_input_event *e = NULL;
    u64 one;
    if (!q) return -1;
    mg_lock_acquire(&q->lock);
    if (q->count) {
        e = q->events[q->head];
        q->head = (q->head + 1) % (int)MG_COUNT(q->events);
        q->count--;
        mg_fd_read(q->event_fd, &one, 8);
    }
    mg_lock_release(&q->lock);
    if (!e) return -1;
    *out = e;
    return 0;
}

static int g_iq_pre_dispatch(mg_input_queue *q, g_input_event *e) { (void)q; (void)e; return 0; }
static void g_iq_finish(mg_input_queue *q, g_input_event *e, int handled)
{
    if (!handled && q && e && e->type == EV_KEY) {
        mg_lock_acquire(&q->lock);
        if (q->unhandled_key) q->unhandled_key(q->unhandled_key_ctx, e->keycode, e->action == 0);
        mg_lock_release(&q->lock);
    }
    free(e);
}

static int g_ev_type(const g_input_event *e) { return e->type; }
static int g_ev_device(const g_input_event *e) { return e->full ? e->device : e->source == INPUT_MOUSE ? 0 : 1; }
static int g_ev_source(const g_input_event *e) { return e->source; }
static int g_mo_action(const g_input_event *e) { return e->action; }
static int g_mo_flags(const g_input_event *e) { return e->flags; }
static int g_mo_meta(const g_input_event *e) { return e->meta; }
static int g_mo_zero(const g_input_event *e) { (void)e; return 0; }
static i64 g_mo_down_time(const g_input_event *e) { return e->down_time; }
static i64 g_mo_event_time(const g_input_event *e) { return e->event_time; }
/* (Pointer indexes and counts are size_t's.) */
static size_t g_mo_count(const g_input_event *e) { return (size_t)e->pointer_count; }
static int g_mo_pointer_id(const g_input_event *e, size_t i) { return i < (size_t)e->pointer_count ? e->ids[i] : -1; }
/* Floats go back to the guest as it takes them: gfloat, the bits on 32-bit ARM. */
static float axis_of(const g_input_event *e, int axis, size_t i)
{
    if (i >= (size_t)e->pointer_count || axis < 0) return 0.0f;
    if (e->full) return axis < MG_INPUT_AXES ? e->axes[i][axis] : 0.0f;
    if (axis == 0) return e->xs[i];
    if (axis == 1) return e->ys[i];
    if (axis == 2) return e->source == INPUT_TOUCHSCREEN || e->action == SCROLL ? 1.0f : 0.0f;
    if (axis == 3) return e->source != INPUT_MOUSE ? 1.0f : e->action == SCROLL ? 0.1f : 0.0f;
    if (axis >= 4 && axis <= 7) return e->source == INPUT_TOUCHSCREEN ? 1.0f : 0.0f;
    if (axis == 9 && e->source == INPUT_MOUSE) return e->vscroll;
    if (axis == 10 && e->source == INPUT_MOUSE) return e->hscroll;
    return 0.0f;
}
static gfloat g_mo_x(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 0, i)); }
static gfloat g_mo_y(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 1, i)); }
static gfloat g_mo_pressure(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 2, i)); }
static gfloat g_mo_size(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 3, i)); }
static gfloat g_mo_touch_major(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 4, i)); }
static gfloat g_mo_touch_minor(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 5, i)); }
static gfloat g_mo_tool_major(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 6, i)); }
static gfloat g_mo_tool_minor(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 7, i)); }
static gfloat g_mo_orientation(const g_input_event *e, size_t i) { return mg_gfb(axis_of(e, 8, i)); }
static int g_mo_buttons(const g_input_event *e) { return e->full ? e->button_state : 0; }
static int g_mo_action_button(const g_input_event *e) { return e->full ? e->action_button : 0; }
static int g_mo_edges(const g_input_event *e) { return e->full ? e->edge_flags : 0; }
static int g_key_scan(const g_input_event *e) { return e->full ? e->scancode : 0; }
static gfloat g_mo_fzero(const g_input_event *e, size_t i) { (void)e; (void)i; return mg_gfb(0.0f); }
static gfloat g_mo_fzero0(const g_input_event *e) { (void)e; return mg_gfb(0.0f); }
static gfloat g_mo_fone0(const g_input_event *e) { (void)e; return mg_gfb(1.0f); }
static gfloat g_mo_axis(const g_input_event *e, int axis, size_t i)
{
    if (e->full) return mg_gfb(axis_of(e, axis, i));
    if (axis == 0) return g_mo_x(e, i);
    if (axis == 1) return g_mo_y(e, i);
    return mg_gfb(axis_of(e, axis, i));
}
static size_t g_mo_hist_size(const g_input_event *e) { (void)e; return 0; }
static gfloat g_mo_hist_f(const g_input_event *e, size_t i, size_t h) { (void)h; return g_mo_x(e, i); }
static gfloat g_mo_hist_fy(const g_input_event *e, size_t i, size_t h) { (void)h; return g_mo_y(e, i); }
static i64 g_mo_hist_time(const g_input_event *e, size_t h) { (void)h; return e->event_time; }
static int g_mo_tool(const g_input_event *e, size_t i)
{
    return e->full && i < (size_t)e->pointer_count ? e->tools[i] :
           i >= (size_t)e->pointer_count ? 0 : e->source == INPUT_MOUSE ? 3 : 1;   /* MOUSE / FINGER */
}
static int g_key_action(const g_input_event *e) { return e->action; }
static int g_key_code(const g_input_event *e) { return e->keycode; }
static int g_key_repeat(const g_input_event *e) { return e->repeat; }

/* =========================================================== AAssetManager */

typedef struct g_asset {
    const u8 *data;        /* the whole asset in memory, once something needs it there */
    u8 *owned;
    u64 size, pos;
    u64 file_offset;       /* of an asset stored without compression: where it is in the APK */
    bool stored;
    const mg_zip *zip;
    const mg_zip_entry *entry;
} g_asset;

/* The asset's bytes in memory: read now if they have not been (a stored asset is read from the APK piece by piece until then). */
static const u8 *asset_bytes(g_asset *a)
{
    size_t n = 0;
    if (a->data) return a->data;
    a->owned = mg_zip_read(a->zip, a->entry, 1u << 30, &n);
    a->data = a->owned;
    return a->data;
}

static int g_asset_manager_tag;
void *mg_asset_manager(void) { return &g_asset_manager_tag; }

/*
 * A manager of other APKs than the app's (mg_asset_manager_of): another package's, whose assets native code asks for with
 * that package's AssetManager. There was the app's manager alone, whatever AssetManager native code named: the map of
 * microG's Google Maps (MapLibre's libmapbox-gl.so, given the AssetManager of microG's context) asked for microG's
 * sprites and glyphs ("asset://Roboto%20Medium/0-255.pbf"), they were looked for in the app's APKs, and every one was
 * "Could not read asset" (Citymapper, 0.1.0.690).
 */
typedef struct g_asset_set {
    struct g_asset_set *next;
    int count;
    const mg_zip *apks[1];             /* `count` of them */
} g_asset_set;

static g_asset_set *g_asset_sets;
static mg_lock g_asset_sets_lock = MG_LOCK_INIT;

void *mg_asset_manager_of(const struct mg_zip *const *apks, int count)
{
    g_asset_set *s;
    if (count < 0) count = 0;
    mg_lock_acquire(&g_asset_sets_lock);
    for (s = g_asset_sets; s; s = s->next)
        if (s->count == count && (!count || !memcmp(s->apks, apks, sizeof(*apks) * (size_t)count))) break;
    if (!s) {
        s = (g_asset_set *)mg_alloc(sizeof(*s) + sizeof(*apks) * (size_t)count);
        s->count = count;
        if (count) memcpy(s->apks, apks, sizeof(*apks) * (size_t)count);
        s->next = g_asset_sets;
        g_asset_sets = s;
    }
    mg_lock_release(&g_asset_sets_lock);
    return s;
}

/* The i-th APK a manager reads, NULL past its last: the set's for one of mg_asset_manager_of's, the app's for any other. */
static const mg_zip *manager_apk(void *mgr, int i)
{
    const g_asset_set *s = NULL;
    if (mgr && mgr != (void *)&g_asset_manager_tag) {
        mg_lock_acquire(&g_asset_sets_lock);
        for (s = g_asset_sets; s && (void *)s != mgr; s = s->next) {}
        mg_lock_release(&g_asset_sets_lock);
    }
    if (!s) return mg_ld_apk_at(i);
    return i >= 0 && i < s->count ? s->apks[i] : NULL;
}

static g_asset *g_am_open(void *mgr, const char *name, int mode)
{
    char path[512];
    int i;
    (void)mode;
    if (!name) return NULL;
    while (*name == '/') name++;
    snprintf(path, sizeof(path), "assets/%s", name);
    for (i = 0;; i++) {
        const mg_zip *z = manager_apk(mgr, i);
        const mg_zip_entry *e;
        g_asset *a;
        if (!z) return NULL;
        e = mg_zip_find(z, path);
        if (!e) continue;
        a = (g_asset *)mg_alloc(sizeof(*a));
        a->zip = z;
        a->entry = e;
        a->size = e->usize;
        a->stored = mg_zip_stored_at(z, e, &a->file_offset);
        if (!a->stored && !asset_bytes(a)) {
            mg_warn("asset %s could not be read", name);
            free(a);
            return NULL;
        }
        return a;
    }
}

static void g_asset_close(g_asset *a)
{
    if (!a) return;
    free(a->owned);
    free(a);
}

static int g_asset_read(g_asset *a, void *buf, size_t n)
{
    u64 left;
    if (!a) return -1;
    left = a->size - a->pos;
    if (n > left) n = (size_t)left;
    if (a->data) memcpy(buf, a->data + a->pos, n);
    else if (!mg_zip_pread(a->zip, a->file_offset + a->pos, buf, n)) return -1;
    a->pos += n;
    return (int)n;
}

static i64 g_asset_seek64(g_asset *a, i64 offset, int whence)
{
    i64 at;
    if (!a) return -1;
    at = whence == 0 ? offset : whence == 1 ? (i64)a->pos + offset : (i64)a->size + offset;
    if (at < 0 || (u64)at > a->size) return -1;
    a->pos = (u64)at;
    return at;
}
/* (The plain forms' offsets are off_t's: longs, 32 bits in 32-bit Android.) */
static goff g_asset_seek(g_asset *a, goff offset, int whence) { return (goff)g_asset_seek64(a, offset, whence); }
static goff g_asset_length(g_asset *a) { return a ? (goff)a->size : 0; }
static i64 g_asset_length64(g_asset *a) { return a ? (i64)a->size : 0; }
static goff g_asset_remaining(g_asset *a) { return a ? (goff)(a->size - a->pos) : 0; }
static i64 g_asset_remaining64(g_asset *a) { return a ? (i64)(a->size - a->pos) : 0; }
static const void *g_asset_buffer(g_asset *a) { return a ? asset_bytes(a) : NULL; }
static int g_asset_is_allocated(g_asset *a) { return a && !a->stored ? 1 : 0; }

/* A descriptor on the APK and where the asset is in it: only for assets stored without compression. */
static int g_asset_open_fd64(g_asset *a, i64 *start, i64 *length)
{
    int fd;
    if (!a || !a->stored) return -1;
    fd = mg_fd_open_host(a->zip->path, MG_O_READ);
    if (fd < 0) return -1;
    *start = (i64)a->file_offset;
    *length = (i64)a->size;
    return fd;
}
static int g_asset_open_fd(g_asset *a, goff *start, goff *length)
{
    i64 s = 0, l = 0;
    int fd = g_asset_open_fd64(a, &s, &l);
    if (fd >= 0) {
        *start = (goff)s;
        *length = (goff)l;
    }
    return fd;
}

typedef struct g_asset_dir {
    char **names;
    int count, cap, at;
    size_t skip;
} g_asset_dir;

static void dir_collect(const mg_zip_entry *e, void *user)
{
    g_asset_dir *d = (g_asset_dir *)user;
    const char *rest = e->name + d->skip;
    int i;
    if (!*rest || strchr(rest, '/')) return;       /* files of this folder only, as Android lists them */
    for (i = 0; i < d->count; i++)
        if (!strcmp(d->names[i], rest)) return;
    if (d->count == d->cap) {
        d->cap = d->cap ? d->cap * 2 : 32;
        d->names = (char **)mg_realloc(d->names, sizeof(char *) * (size_t)d->cap);
    }
    d->names[d->count++] = mg_strdup(rest);
}

static g_asset_dir *g_am_open_dir(void *mgr, const char *name)
{
    g_asset_dir *d = (g_asset_dir *)mg_alloc(sizeof(*d));
    char prefix[512];
    int i;
    while (name && *name == '/') name++;
    if (name && *name) snprintf(prefix, sizeof(prefix), "assets/%s/", name);
    else snprintf(prefix, sizeof(prefix), "assets/");
    d->skip = strlen(prefix);
    for (i = 0; manager_apk(mgr, i); i++) mg_zip_each(manager_apk(mgr, i), prefix, dir_collect, d);
    return d;
}
static const char *g_ad_next(g_asset_dir *d) { return d && d->at < d->count ? d->names[d->at++] : NULL; }
static void g_ad_rewind(g_asset_dir *d) { if (d) d->at = 0; }
static void g_ad_close(g_asset_dir *d)
{
    int i;
    if (!d) return;
    for (i = 0; i < d->count; i++) free(d->names[i]);
    free(d->names);
    free(d);
}
/* (AAssetManager_fromJava is drivers/mg_java_ndk.c's: the app's manager, or one of another package's APKs for that package's AssetManager.) */

/* ========================================================== AConfiguration */

typedef struct g_config {
    int width, height, density;
} g_config;
static g_config g_device = { 1280, 720, 320 };

void mg_configuration_set(int width, int height, int density_dpi)
{
    g_device.width = width;
    g_device.height = height;
    g_device.density = density_dpi > 0 ? density_dpi : 320;
}

static g_config *g_cfg_new(void)
{
    g_config *c = (g_config *)mg_g_malloc(sizeof(*c));
    if (c) *c = g_device;
    return c;
}
static void g_cfg_delete(g_config *c) { mg_g_free(c); }
static void g_cfg_from_am(g_config *c, void *am) { (void)am; if (c) *c = g_device; }
static void g_cfg_copy(g_config *d, const g_config *s) { if (d && s) *d = *s; }
static int g_cfg_zero(const g_config *c) { (void)c; return 0; }
static void g_cfg_set(g_config *c, int v) { (void)c; (void)v; }
/* The phone's language and region (mg_locale_parts): AConfiguration has two letters of each, nothing written for none. */
static void g_cfg_language(const g_config *c, char *out)
{
    char language[8], region[8];
    (void)c;
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    out[0] = language[0];
    out[1] = language[0] ? language[1] : 0;
}
static void g_cfg_country(const g_config *c, char *out)
{
    char language[8], region[8];
    (void)c;
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    out[0] = region[0];
    out[1] = region[0] ? region[1] : 0;
}
static void g_cfg_set_str(g_config *c, const char *v) { (void)c; (void)v; }
static int g_cfg_orientation(const g_config *c) { return c->width >= c->height ? 2 : 1; }   /* LAND, PORT */
static int g_cfg_touchscreen(const g_config *c) { (void)c; return 3; }                      /* FINGER */
static int g_cfg_density(const g_config *c) { return c->density; }
static int g_cfg_one(const g_config *c) { (void)c; return 1; }                              /* NOKEYS, NONAV, *_NO, UI_MODE_TYPE_NORMAL */
static int g_cfg_sdk(const g_config *c) { (void)c; return mg_sdk_level(); }
static int g_cfg_screen_size(const g_config *c) { (void)c; return 2; }                      /* NORMAL */
static int g_cfg_screen_long(const g_config *c) { return (c->width > c->height ? c->width * 3 > c->height * 5 : c->height * 3 > c->width * 5) ? 2 : 1; }
static int g_cfg_width_dp(const g_config *c) { return c->width * 160 / c->density; }
static int g_cfg_height_dp(const g_config *c) { return c->height * 160 / c->density; }
static int g_cfg_smallest_dp(const g_config *c) { return (c->width < c->height ? c->width : c->height) * 160 / c->density; }
static int g_cfg_diff(const g_config *a, const g_config *b) { return memcmp(a, b, sizeof(*a)) != 0; }

/* ============================================================== the rest */

/* (Sensors, ASensorManager and the rest, are mg_sensors.c's.) */

/*
 * ASharedMemory (API 26): the descriptor layer's shared memory (mg_fd_shm_create). Chromium's linker keeps a copy of its
 * library's relocated RELRO in one, for its other processes; Gecko's IPC makes its shared memory with it. There is no
 * other process here, and a mapping is a copy (mg_fd.h): what is written through one mapping is seen by a mapping made
 * after it is unmapped, not by one alive at the same time.
 */
static int g_ashmem_create(const char *name, size_t size) { return mg_fd_shm_create(name, size); }
static size_t g_ashmem_size(int fd)
{
    i64 n = mg_fd_shm_size(fd);
    return n < 0 ? 0 : (size_t)n;
}
static int g_ashmem_set_prot(int fd, int prot) { return mg_fd_shm_set_prot(fd, prot); }
static int g_ashmem_from_java(void *env, void *pfd) { (void)env; (void)pfd; return -1; }

/*
 * The system's fonts (API 29, <android/font.h>, <android/system_fonts.h>): the font files in /system/fonts, the Android
 * root's, one AFont each, in the folder's order. A file's weight and slant are read from its name as Android's own are
 * named (Roboto-BoldItalic.ttf: 700, italic); no locale, the first face of a collection, no variation axes. Gecko and
 * Chromium enumerate the fonts so; their imports are weak in Gecko, and a call to one nobody provides went to address 0.
 */
typedef struct g_font_iter {
    char **paths;
    int n, at;
} g_font_iter;

typedef struct g_font {
    char *path;
    u16 weight;
    bool italic;
} g_font;

static g_font_iter *g_font_iter_open(void)
{
    typedef void *(*opendir_fn)(const char *);
    typedef u8 *(*readdir_fn)(void *);
    typedef int (*closedir_fn)(void *);
    g_font_iter *it = (g_font_iter *)mg_alloc(sizeof(*it));
    void *dir = ((opendir_fn)mg_bionic_find("opendir"))("/system/fonts");
    u8 *e;
    int cap = 0;
    if (!dir) return it;
    while ((e = ((readdir_fn)mg_bionic_find("readdir"))(dir)) != NULL) {
        const char *name = (const char *)e + 19, *dot = strrchr(name, '.');   /* struct dirent's d_name */
        if (!dot || (strcmp(dot, ".ttf") && strcmp(dot, ".otf") && strcmp(dot, ".ttc"))) continue;
        if (it->n == cap) {
            cap = cap ? cap * 2 : 64;
            it->paths = (char **)mg_realloc(it->paths, sizeof(char *) * (size_t)cap);
        }
        it->paths[it->n++] = mg_sprintf("/system/fonts/%s", name);
    }
    ((closedir_fn)mg_bionic_find("closedir"))(dir);
    return it;
}

static void g_font_iter_close(g_font_iter *it)
{
    int i;
    if (!it) return;
    for (i = 0; i < it->n; i++) free(it->paths[i]);
    free(it->paths);
    free(it);
}

static g_font *g_font_iter_next(g_font_iter *it)
{
    static const struct { const char *word; u16 weight; } weights[] = {
        { "Thin", 100 }, { "ExtraLight", 200 }, { "Light", 300 }, { "Medium", 500 }, { "SemiBold", 600 }, { "ExtraBold", 800 },
        { "Bold", 700 }, { "Black", 900 },
    };
    g_font *f;
    const char *name;
    size_t i;
    if (!it || it->at >= it->n) return NULL;
    f = (g_font *)mg_alloc(sizeof(*f));
    f->path = mg_strdup(it->paths[it->at++]);
    name = strrchr(f->path, '/') + 1;
    f->weight = 400;
    for (i = 0; i < MG_COUNT(weights); i++)
        if (strstr(name, weights[i].word)) {
            f->weight = weights[i].weight;
            break;
        }
    f->italic = strstr(name, "Italic") != NULL;
    return f;
}

static void g_font_close(g_font *f)
{
    if (!f) return;
    free(f->path);
    free(f);
}
static const char *g_font_path(const g_font *f) { return f ? f->path : NULL; }
static u32 g_font_weight(const g_font *f) { return f ? f->weight : 400; }
static int g_font_italic(const g_font *f) { return f && f->italic; }
static const char *g_font_locale(const g_font *f) { (void)f; return NULL; }
static size_t g_font_zero(const g_font *f) { (void)f; return 0; }
static u32 g_font_axis_tag(const g_font *f, u32 i) { (void)f; (void)i; return 0; }
static gfloat g_font_axis_value(const g_font *f, u32 i) { (void)f; (void)i; return mg_gfb(0.0f); }

/*
 * Surface control (Android 10's ASurfaceControl and ASurfaceTransaction): the system compositor's layers, which an app can
 * give buffers to directly. Here no layer can be made: there is no system compositor to give one to, and a window's
 * pictures reach the shell through the layer's own views (drivers/mg_java.c). So every ASurfaceControl_create* answers
 * NULL, and a transaction, which can be made, carries nothing and has nothing to apply; its buffers' fences are closed, as
 * a transaction that took them would close them once done. The functions are there because code asks whether they are, by
 * dlsym, as soon as the platform says it is Android 10 or later: Chromium's gfx::SurfaceControl::IsSupported() CHECKs that
 * every one is (ui/gfx/android/android_surface_control_compat.cc), and the WebView's start ended on that CHECK. It then
 * never makes a layer: its WebView draws in software here (drivers/mg_java_webview.c).
 */
typedef struct g_stransaction {
    u32 magic;
} g_stransaction;

static void *g_sc_none(void *parent, const char *name)
{
    (void)parent;
    mg_note_once("ASurfaceControl_create: \"%s\" -- no system compositor here to make a layer of; NULL", name ? name : "");
    return NULL;
}
static void g_sc_nothing(void *sc) { (void)sc; }
static void *g_st_create(void)
{
    g_stransaction *t = (g_stransaction *)mg_alloc(sizeof(*t));
    t->magic = 0x53544e58u;
    return t;
}
static void g_st_delete(void *t) { free(t); }
static void g_st_nothing1(void *t) { (void)t; }
static void g_st_nothing3(void *t, void *a, void *b) { (void)t; (void)a; (void)b; }
static void g_st_nothing4(void *t, void *a, void *b, void *c) { (void)t; (void)a; (void)b; (void)c; }
static void g_st_set_buffer(void *t, void *sc, void *buffer, int fence)
{
    (void)t;
    (void)sc;
    (void)buffer;
    if (fence >= 0) mg_fd_close(fence);
}
static void g_st_geometry(void *t, void *sc, const void *src, const void *dst, i32 transform) { (void)t; (void)sc; (void)src; (void)dst; (void)transform; }
static int g_stats_fence(void *stats) { (void)stats; return -1; }
static int g_stats_release_fence(void *stats, void *sc) { (void)stats; (void)sc; return -1; }
static i64 g_stats_latch(void *stats) { (void)stats; return 0; }
static void g_stats_controls(void *stats, void ***out, u32 *count)
{
    (void)stats;
    if (out) *out = NULL;
    if (count) *count = 0;
}

/* Tracing: off. */
static int g_trace_enabled(void) { return 0; }
static void g_trace_begin(const char *name) { (void)name; }
static void g_trace_end(void) { }

#define N(n, f) MG_WRAP(n, f)

const mg_sym mg_tab_ndk[] = {
    N("ASystemFontIterator_open", g_font_iter_open), N("ASystemFontIterator_next", g_font_iter_next),
    N("ASystemFontIterator_close", g_font_iter_close), N("AFont_close", g_font_close), N("AFont_getFontFilePath", g_font_path),
    N("AFont_getWeight", g_font_weight), N("AFont_isItalic", g_font_italic), N("AFont_getLocale", g_font_locale),
    N("AFont_getCollectionIndex", g_font_zero), N("AFont_getAxisCount", g_font_zero), N("AFont_getAxisTag", g_font_axis_tag),
    N("AFont_getAxisValue", g_font_axis_value),
    N("ASharedMemory_create", g_ashmem_create), N("ASharedMemory_getSize", g_ashmem_size), N("ASharedMemory_setProt", g_ashmem_set_prot),
    N("ASharedMemory_dupFromJava", g_ashmem_from_java),
    N("ASurfaceControl_createFromWindow", g_sc_none), N("ASurfaceControl_create", g_sc_none), N("ASurfaceControl_acquire", g_sc_nothing),
    N("ASurfaceControl_release", g_sc_nothing), N("ASurfaceTransaction_create", g_st_create), N("ASurfaceTransaction_delete", g_st_delete),
    N("ASurfaceTransaction_apply", g_st_nothing1), N("ASurfaceTransaction_setOnComplete", g_st_nothing3),
    N("ASurfaceTransaction_setOnCommit", g_st_nothing3), N("ASurfaceTransaction_reparent", g_st_nothing3),
    N("ASurfaceTransaction_setVisibility", g_st_nothing3), N("ASurfaceTransaction_setZOrder", g_st_nothing3),
    N("ASurfaceTransaction_setBuffer", g_st_set_buffer), N("ASurfaceTransaction_setGeometry", g_st_geometry),
    N("ASurfaceTransaction_setBufferTransparency", g_st_nothing3), N("ASurfaceTransaction_setDamageRegion", g_st_nothing4),
    N("ASurfaceTransaction_setBufferDataSpace", g_st_nothing3), N("ASurfaceTransaction_setHdrMetadata_cta861_3", g_st_nothing3),
    N("ASurfaceTransaction_setHdrMetadata_smpte2086", g_st_nothing3), N("ASurfaceTransaction_setFrameRate", g_st_nothing4),
    N("ASurfaceTransaction_setEnableBackPressure", g_st_nothing3),
    N("ASurfaceTransactionStats_getPresentFenceFd", g_stats_fence), N("ASurfaceTransactionStats_getLatchTime", g_stats_latch),
    N("ASurfaceTransactionStats_getASurfaceControls", g_stats_controls),
    N("ASurfaceTransactionStats_releaseASurfaceControls", g_sc_nothing),
    N("ASurfaceTransactionStats_getPreviousReleaseFenceFd", g_stats_release_fence),
    N("ANativeWindow_acquire", mg_nwindow_acquire), N("ANativeWindow_release", mg_nwindow_release),
    N("ANativeWindow_getWidth", g_nw_width), N("ANativeWindow_getHeight", g_nw_height), N("ANativeWindow_getFormat", g_nw_format),
    N("ANativeWindow_getBuffersDataSpace", g_nw_dataspace),
    N("ANativeWindow_setBuffersGeometry", g_nw_set_geometry), N("ANativeWindow_lock", g_nw_lock),
    N("ANativeWindow_unlockAndPost", g_nw_unlock), N("ANativeWindow_setBuffersTransform", g_nw_ok), N("ANativeWindow_setFrameRate", g_nw_ok),
    N("AChoreographer_getInstance", g_choreo_instance), N("AChoreographer_postFrameCallback", g_choreo_post),
    N("AChoreographer_postFrameCallback64", g_choreo_post64), N("AChoreographer_postFrameCallbackDelayed", g_choreo_post_delayed),
    N("AChoreographer_postFrameCallbackDelayed64", g_choreo_post_delayed64),
    N("ALooper_forThread", g_looper_for_thread), N("ALooper_prepare", g_looper_prepare), N("ALooper_acquire", g_looper_acquire),
    N("ALooper_release", g_looper_release), N("ALooper_pollOnce", g_looper_poll_once), N("ALooper_pollAll", g_looper_poll_all),
    N("ALooper_wake", g_looper_wake), N("ALooper_addFd", g_looper_add_fd), N("ALooper_removeFd", g_looper_remove_fd),
    N("AInputQueue_attachLooper", g_iq_attach), N("AInputQueue_detachLooper", g_iq_detach), N("AInputQueue_hasEvents", g_iq_has_events),
    N("AInputQueue_getEvent", g_iq_get_event), N("AInputQueue_preDispatchEvent", g_iq_pre_dispatch), N("AInputQueue_finishEvent", g_iq_finish),
    N("AInputEvent_getType", g_ev_type), N("AInputEvent_getDeviceId", g_ev_device), N("AInputEvent_getSource", g_ev_source),
    N("AMotionEvent_getAction", g_mo_action), N("AMotionEvent_getFlags", g_mo_flags), N("AMotionEvent_getMetaState", g_mo_meta),
    N("AMotionEvent_getButtonState", g_mo_buttons), N("AMotionEvent_getEdgeFlags", g_mo_edges), N("AMotionEvent_getActionButton", g_mo_action_button),
    N("AMotionEvent_getClassification", g_mo_zero), N("AMotionEvent_getDownTime", g_mo_down_time),
    N("AMotionEvent_getEventTime", g_mo_event_time), N("AMotionEvent_getPointerCount", g_mo_count), N("AMotionEvent_getPointerId", g_mo_pointer_id),
    N("AMotionEvent_getToolType", g_mo_tool), N("AMotionEvent_getX", g_mo_x), N("AMotionEvent_getY", g_mo_y),
    N("AMotionEvent_getRawX", g_mo_x), N("AMotionEvent_getRawY", g_mo_y), N("AMotionEvent_getPressure", g_mo_pressure),
    N("AMotionEvent_getSize", g_mo_size), N("AMotionEvent_getTouchMajor", g_mo_touch_major), N("AMotionEvent_getTouchMinor", g_mo_touch_minor),
    N("AMotionEvent_getToolMajor", g_mo_tool_major), N("AMotionEvent_getToolMinor", g_mo_tool_minor), N("AMotionEvent_getOrientation", g_mo_orientation),
    N("AMotionEvent_getAxisValue", g_mo_axis), N("AMotionEvent_getXOffset", g_mo_fzero0), N("AMotionEvent_getYOffset", g_mo_fzero0),
    N("AMotionEvent_getXPrecision", g_mo_fone0), N("AMotionEvent_getYPrecision", g_mo_fone0), N("AMotionEvent_getHistorySize", g_mo_hist_size),
    N("AMotionEvent_getHistoricalX", g_mo_hist_f), N("AMotionEvent_getHistoricalY", g_mo_hist_fy),
    N("AMotionEvent_getHistoricalEventTime", g_mo_hist_time),
    N("AKeyEvent_getAction", g_key_action), N("AKeyEvent_getKeyCode", g_key_code), N("AKeyEvent_getRepeatCount", g_key_repeat),
    N("AKeyEvent_getFlags", g_mo_flags), N("AKeyEvent_getMetaState", g_mo_meta), N("AKeyEvent_getScanCode", g_key_scan),
    N("AKeyEvent_getDownTime", g_mo_down_time), N("AKeyEvent_getEventTime", g_mo_event_time),
    N("AAssetManager_open", g_am_open), N("AAssetManager_openDir", g_am_open_dir),
    N("AAsset_close", g_asset_close), N("AAsset_read", g_asset_read), N("AAsset_seek", g_asset_seek), N("AAsset_seek64", g_asset_seek64),
    N("AAsset_getLength", g_asset_length), N("AAsset_getLength64", g_asset_length64), N("AAsset_getRemainingLength", g_asset_remaining),
    N("AAsset_getRemainingLength64", g_asset_remaining64), N("AAsset_getBuffer", g_asset_buffer), N("AAsset_isAllocated", g_asset_is_allocated),
    N("AAsset_openFileDescriptor", g_asset_open_fd), N("AAsset_openFileDescriptor64", g_asset_open_fd64),
    N("AAssetDir_getNextFileName", g_ad_next), N("AAssetDir_rewind", g_ad_rewind), N("AAssetDir_close", g_ad_close),
    N("AConfiguration_new", g_cfg_new), N("AConfiguration_delete", g_cfg_delete), N("AConfiguration_fromAssetManager", g_cfg_from_am),
    N("AConfiguration_copy", g_cfg_copy), N("AConfiguration_diff", g_cfg_diff), N("AConfiguration_getMcc", g_cfg_zero),
    N("AConfiguration_getMnc", g_cfg_zero), N("AConfiguration_getLanguage", g_cfg_language), N("AConfiguration_getCountry", g_cfg_country),
    N("AConfiguration_getOrientation", g_cfg_orientation), N("AConfiguration_getTouchscreen", g_cfg_touchscreen),
    N("AConfiguration_getDensity", g_cfg_density), N("AConfiguration_getKeyboard", g_cfg_one), N("AConfiguration_getNavigation", g_cfg_one),
    N("AConfiguration_getKeysHidden", g_cfg_one), N("AConfiguration_getNavHidden", g_cfg_one), N("AConfiguration_getSdkVersion", g_cfg_sdk),
    N("AConfiguration_getScreenSize", g_cfg_screen_size), N("AConfiguration_getScreenLong", g_cfg_screen_long),
    N("AConfiguration_getUiModeType", g_cfg_one), N("AConfiguration_getUiModeNight", g_cfg_one),
    N("AConfiguration_getScreenWidthDp", g_cfg_width_dp), N("AConfiguration_getScreenHeightDp", g_cfg_height_dp),
    N("AConfiguration_getSmallestScreenWidthDp", g_cfg_smallest_dp), N("AConfiguration_getLayoutDirection", g_cfg_zero),
    N("AConfiguration_setOrientation", g_cfg_set), N("AConfiguration_setDensity", g_cfg_set), N("AConfiguration_setSdkVersion", g_cfg_set),
    N("AConfiguration_setLanguage", g_cfg_set_str), N("AConfiguration_setCountry", g_cfg_set_str),
    N("ATrace_isEnabled", g_trace_enabled), N("ATrace_beginSection", g_trace_begin), N("ATrace_endSection", g_trace_end),
    MG_END
};
