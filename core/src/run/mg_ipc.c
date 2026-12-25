/*
 * A channel between two processes over a shared file and its byte-range locks (mg_ipc.h says how it works).
 */
#include "../mg_base.h"
#include "mg_ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IPC_MAGIC 0x5049474Du   /* "MGIP" */
#define IPC_VERSION 1
#define IPC_HEAD 4096
#define IPC_CHUNK (64 * 1024 - 16)

/* The lock bytes lie past the data, at 1 GB: a mapped view ignores locks, a read or write through a handle would not. */
#define LOCK_BASE (1ull << 30)
#define ALIVE_CLIENT (LOCK_BASE + 0)
#define ALIVE_SERVER (LOCK_BASE + 1)
/* Slot s, direction d (0: to the server, signalled by the client; 1: to the client, by the server), byte k (0, 1). */
#define SIGNAL(s, d, k) (LOCK_BASE + 16 + (u64)(s) * 4 + (u64)(d) * 2 + (u64)(k))

enum { MORE = 1, GO_ON = 2 };

typedef struct {
    volatile i32 seq;        /* pieces written in this direction so far */
    volatile u32 len;        /* this piece's bytes */
    volatile u32 total;      /* the whole message's, in its first piece */
    volatile u32 flags;      /* MORE: pieces follow; GO_ON: the receiver's go-ahead for the next piece, no data */
    u8 data[IPC_CHUNK];
} half_t;

typedef struct {
    half_t way[2];
} slot_t;

typedef struct {
    volatile u32 magic, version, slots, chunk;
    volatile u32 client_pid, client_uid, server_pid, server_uid;
    volatile i32 server_ready;
} head_t;

#define IPC_SIZE ((size_t)IPC_HEAD + sizeof(slot_t) * MG_IPC_SLOTS)

struct mg_ipc {
    bool server;
    char *path;
    mg_xfile *alive;          /* holds this side's alive byte; the mapping is its */
    mg_xfile *watch;          /* waits on the other's */
    u8 *map;
    head_t *head;
    slot_t *slot;
    struct {
        mg_xfile *x;
        u8 k_send, k_recv;    /* the byte this side holds in its direction; the one it waits on in the other's */
        i32 sent, got;        /* pieces sent and received on the slot */
        bool busy;            /* one of this side's calls has it (mg_ipc_slot_take) */
    } s[MG_IPC_SLOTS];
    mg_lock lock;
    mg_cond freed;
    volatile i32 users;       /* calls under way, and the channel's own reference until it is closed */
    volatile i32 dead, closing;
};

static int my_dir(const mg_ipc *c) { return c->server ? 1 : 0; }

/* MG_IPC_TRACE=1: each signal and wake said on stderr (the channel's own diagnosis). */
static int g_trace = -1;
static void trace(const mg_ipc *c, int s, const char *what, int d, int k, i32 seq, i32 got)
{
    if (g_trace < 0) g_trace = getenv("MG_IPC_TRACE") != NULL;
    if (g_trace)
        fprintf(stderr, "ipc %s s%d %s d%d k%d seq %d got %d t%u\n", c->server ? "server" : "client", s, what, d, k, (int)seq, (int)got,
                (unsigned)mg_thread_self_id());
}

static void hold(mg_ipc *c) { mg_atomic_add(&c->users, 1); }

/*
 * The last of the calls under way, the channel closed: its handles and the file's view go (and the client's file). The
 * structure itself stays, its handles NULL: a call that comes after the end (another thread of the caller's, which had the
 * channel before it was closed) finds it closed and touches nothing (each call looks before it uses a handle).
 */
static void unhold(mg_ipc *c)
{
    int s;
    if (mg_atomic_add(&c->users, -1) != 0) return;
    for (s = 0; s < MG_IPC_SLOTS; s++) {
        mg_xfile_close(c->s[s].x);
        c->s[s].x = NULL;
    }
    mg_xfile_close(c->watch);
    c->watch = NULL;
    if (c->map) mg_xfile_unmap(c->map, IPC_SIZE);
    c->map = NULL;
    c->head = NULL;
    c->slot = NULL;
    mg_xfile_close(c->alive);
    c->alive = NULL;
    if (!c->server && c->path) mg_path_remove(c->path, NULL);
    free(c->path);
    c->path = NULL;
}

static mg_ipc *open_side(const char *path, bool server, int *err)
{
    mg_ipc *c = (mg_ipc *)calloc(1, sizeof(*c));
    int s;
    if (!c) {
        if (err) *err = MG_E_NOSPC;
        return NULL;
    }
    c->server = server;
    c->path = mg_strdup(path);
    mg_lock_init(&c->lock);
    mg_cond_init(&c->freed);
    c->users = 1;
    c->alive = mg_xfile_open(path, IPC_SIZE, err);
    if (!c->alive) goto fail;
    c->watch = mg_xfile_open(path, IPC_SIZE, err);
    if (!c->watch) goto fail;
    for (s = 0; s < MG_IPC_SLOTS; s++)
        if (!(c->s[s].x = mg_xfile_open(path, IPC_SIZE, err))) goto fail;
    c->map = (u8 *)mg_xfile_map(c->alive, IPC_SIZE);
    if (!c->map) {
        if (err) *err = MG_E_IO;
        goto fail;
    }
    c->head = (head_t *)c->map;
    c->slot = (slot_t *)(c->map + IPC_HEAD);
    return c;
fail:
    c->server = true;   /* (nothing of the file is removed for a failure to open it) */
    c->closing = 1;
    unhold(c);
    free(c);            /* (never handed out: nobody else has it) */
    return NULL;
}

mg_ipc *mg_ipc_create(const char *host_path, u32 uid, int *err)
{
    mg_ipc *c = open_side(host_path, false, err);
    int s, d;
    if (!c) return NULL;
    /*
     * Its own bytes held before anyone can wait on them: its alive byte, and its first in each slot's direction to the
     * server. A file another client holds, or a server of an earlier client of that name still holds, is not taken: the
     * name is someone else's (the caller names its file by its process, and tries another).
     */
    if (!mg_xfile_take(c->alive, ALIVE_CLIENT, 0)) goto busy;
    if (!mg_xfile_take(c->watch, ALIVE_SERVER, 0)) goto busy;
    mg_xfile_give(c->watch, ALIVE_SERVER);
    for (s = 0; s < MG_IPC_SLOTS; s++)
        if (!mg_xfile_take(c->s[s].x, SIGNAL(s, 0, 0), 0)) goto busy;
    memset(c->map, 0, IPC_HEAD);
    for (s = 0; s < MG_IPC_SLOTS; s++)
        for (d = 0; d < 2; d++) {
            half_t *h = &c->slot[s].way[d];
            h->seq = 0;
            h->len = h->total = h->flags = 0;
        }
    c->head->version = IPC_VERSION;
    c->head->slots = MG_IPC_SLOTS;
    c->head->chunk = IPC_CHUNK;
    c->head->client_pid = mg_process_self_id();
    c->head->client_uid = uid;
    mg_atomic_xchg((volatile i32 *)&c->head->magic, (i32)IPC_MAGIC);
    return c;
busy:
    if (err) *err = MG_E_BUSY;
    c->server = true;   /* (the file is left where it is: it is someone else's) */
    mg_ipc_close(c);
    free(c);
    return NULL;
}

mg_ipc *mg_ipc_attach(const char *host_path, u32 uid, int *err)
{
    mg_ipc *c = open_side(host_path, true, err);
    int s;
    if (!c) return NULL;
    if (c->head->magic != IPC_MAGIC || c->head->version != IPC_VERSION || c->head->slots != MG_IPC_SLOTS || c->head->chunk != IPC_CHUNK)
        goto stale;
    /* A client that ended leaves its alive byte free: a file of a process that is gone. */
    if (mg_xfile_take(c->watch, ALIVE_CLIENT, 0)) {
        mg_xfile_give(c->watch, ALIVE_CLIENT);
        goto stale;
    }
    if (!mg_xfile_take(c->alive, ALIVE_SERVER, 0)) goto stale;   /* another server has it */
    for (s = 0; s < MG_IPC_SLOTS; s++)
        if (!mg_xfile_take(c->s[s].x, SIGNAL(s, 1, 0), 0)) goto stale;
    c->head->server_pid = mg_process_self_id();
    c->head->server_uid = uid;
    mg_atomic_xchg(&c->head->server_ready, 1);
    return c;
stale:
    if (err) *err = MG_E_NOENT;
    mg_ipc_close(c);
    free(c);
    return NULL;
}

bool mg_ipc_ready(mg_ipc *c, u32 timeout_ms)
{
    bool ready;
    u64 until = mg_time_monotonic_ns() + (u64)timeout_ms * 1000000ull;
    if (c->server) return true;
    hold(c);
    while (!c->closing && !c->head->server_ready) {
        if (mg_time_monotonic_ns() >= until) break;
        mg_sleep_ns(2000000ull);
    }
    /* (The server holds its alive byte before it says it is ready: a free one is a server that has ended since.) */
    ready = !c->closing && c->head->server_ready;
    if (ready && mg_xfile_take(c->watch, ALIVE_SERVER, 0)) {
        mg_xfile_give(c->watch, ALIVE_SERVER);
        ready = false;
    }
    unhold(c);
    return ready;
}

bool mg_ipc_is_server(const mg_ipc *c) { return c->server; }
bool mg_ipc_dead(const mg_ipc *c) { return c->dead || c->closing; }
u32 mg_ipc_peer_pid(const mg_ipc *c) { return !c->head ? 0 : c->server ? c->head->client_pid : c->head->server_pid; }
u32 mg_ipc_peer_uid(const mg_ipc *c) { return !c->head ? 0 : c->server ? c->head->client_uid : c->head->server_uid; }

static void died(mg_ipc *c)
{
    if (mg_atomic_xchg(&c->dead, 1)) return;
    mg_lock_acquire(&c->lock);
    mg_cond_broadcast(&c->freed);
    mg_lock_release(&c->lock);
}

int mg_ipc_slot_take(mg_ipc *c)
{
    int lo = c->server ? MG_IPC_UP : 0, hi = c->server ? MG_IPC_SLOTS : MG_IPC_UP, s;
    mg_lock_acquire(&c->lock);
    for (;;) {
        if (c->dead || c->closing) {
            mg_lock_release(&c->lock);
            return -1;
        }
        for (s = lo; s < hi; s++)
            if (!c->s[s].busy) {
                c->s[s].busy = true;
                mg_lock_release(&c->lock);
                return s;
            }
        mg_cond_wait(&c->freed, &c->lock);
    }
}

void mg_ipc_slot_give(mg_ipc *c, int slot)
{
    mg_lock_acquire(&c->lock);
    c->s[slot].busy = false;
    mg_cond_signal(&c->freed);
    mg_lock_release(&c->lock);
}

/* This side's signal on a slot: the other byte of its direction taken, the held one let go. */
static void signal_slot(mg_ipc *c, int s)
{
    int d = my_dir(c);
    u8 k = c->s[s].k_send;
    bool took = mg_xfile_take(c->s[s].x, SIGNAL(s, d, 1 - k), MG_XFILE_FOREVER);
    mg_xfile_give(c->s[s].x, SIGNAL(s, d, k));
    trace(c, s, took ? "signal" : "signal (other byte not had)", d, k, c->slot[s].way[d].seq, 0);
    c->s[s].k_send = (u8)(1 - k);
}

/* The other side's signal on a slot, waited for; false when what woke the wait is its end (no new piece). */
static bool wait_slot(mg_ipc *c, int s)
{
    int d = 1 - my_dir(c);
    u8 k = c->s[s].k_recv;
    half_t *h = &c->slot[s].way[d];
    if (!mg_xfile_take(c->s[s].x, SIGNAL(s, d, k), MG_XFILE_FOREVER)) {
        trace(c, s, "the wait failed", d, k, h->seq, c->s[s].got);
        died(c);
        return false;
    }
    mg_xfile_give(c->s[s].x, SIGNAL(s, d, k));
    c->s[s].k_recv = (u8)(1 - k);
    trace(c, s, "woken", d, k, h->seq, c->s[s].got);
    if (h->seq == c->s[s].got || c->closing) {
        /* The byte was let go by the other side's end, or by this side's own closing (mg_ipc_close). */
        died(c);
        return false;
    }
    c->s[s].got = h->seq;
    return true;
}

static void put_piece(mg_ipc *c, int s, const u8 *p, u32 len, u32 total, u32 flags)
{
    half_t *h = &c->slot[s].way[my_dir(c)];
    if (len) memcpy(h->data, p, len);
    h->len = len;
    h->total = total;
    h->flags = flags;
    mg_atomic_xchg(&h->seq, ++c->s[s].sent);
    signal_slot(c, s);
}

bool mg_ipc_send(mg_ipc *c, int slot, const void *msg, size_t n)
{
    const u8 *p = (const u8 *)msg;
    size_t left = n;
    bool ok = false;
    if (slot < 0 || slot >= MG_IPC_SLOTS || n > 0x7FFFFFFFu) return false;
    hold(c);
    if (c->dead || c->closing) goto out;
    for (;;) {
        u32 piece = left > IPC_CHUNK ? IPC_CHUNK : (u32)left;
        bool more = left > piece;
        put_piece(c, slot, p, piece, (u32)n, more ? MORE : 0);
        p += piece;
        left -= piece;
        if (!more) break;
        /* The receiver's go-ahead for the next piece: it has copied this one. */
        if (!wait_slot(c, slot) || !(c->slot[slot].way[1 - my_dir(c)].flags & GO_ON)) {
            died(c);
            goto out;
        }
    }
    ok = true;
out:
    unhold(c);
    return ok;
}

u8 *mg_ipc_receive(mg_ipc *c, int slot, size_t *n)
{
    half_t *h;
    u8 *out = NULL;
    size_t total, have = 0;
    *n = 0;
    if (slot < 0 || slot >= MG_IPC_SLOTS) return NULL;
    hold(c);
    if (c->dead || c->closing || !wait_slot(c, slot)) goto out;
    h = &c->slot[slot].way[1 - my_dir(c)];
    total = h->total;
    out = (u8 *)malloc(total ? total : 1);
    if (!out) goto out;
    for (;;) {
        u32 len = h->len;
        if (len > total - have) len = (u32)(total - have);
        memcpy(out + have, h->data, len);
        have += len;
        if (!(h->flags & MORE)) break;
        put_piece(c, slot, NULL, 0, 0, GO_ON);
        if (!wait_slot(c, slot)) {
            free(out);
            out = NULL;
            goto out;
        }
    }
    *n = have;
out:
    unhold(c);
    return out;
}

void mg_ipc_watch(mg_ipc *c)
{
    hold(c);
    if (!c->dead && !c->closing && mg_xfile_take(c->watch, c->server ? ALIVE_CLIENT : ALIVE_SERVER, MG_XFILE_FOREVER))
        mg_xfile_give(c->watch, c->server ? ALIVE_CLIENT : ALIVE_SERVER);
    died(c);
    unhold(c);
}

void mg_ipc_close(mg_ipc *c)
{
    int s, d;
    if (!c || mg_atomic_xchg(&c->closing, 1)) return;
    d = my_dir(c);
    mg_lock_acquire(&c->lock);
    mg_cond_broadcast(&c->freed);
    mg_lock_release(&c->lock);
    /*
     * This side's bytes let go: its alive byte (the other side's watch learns of the end) and both of its direction in each
     * slot (a wait of the other side's on one ends, and finds nothing new). Its own waits end as the other side does the
     * same, or ends; the last of them takes the handles and the view away (unhold).
     */
    if (c->alive) mg_xfile_give(c->alive, c->server ? ALIVE_SERVER : ALIVE_CLIENT);
    for (s = 0; s < MG_IPC_SLOTS; s++)
        if (c->s[s].x) {
            mg_xfile_give(c->s[s].x, SIGNAL(s, d, 0));
            mg_xfile_give(c->s[s].x, SIGNAL(s, d, 1));
        }
    unhold(c);
}
