/*
 * The adb daemon's transport (docs/ADB.md): adb's messages over TCP, the host's authorization by its RSA key, and the
 * streams its services run on.
 *
 * The protocol as AOSP's packages/modules/adb describes it (protocol.txt): messages of six little-endian words -- command,
 * two arguments, the payload's length, its checksum, the command's complement -- and the payload. CNXN and AUTH before
 * anything else; then each OPEN is a stream, which our OKAY makes, whose WRTEs go one at a time each way (the next only
 * after the other side's OKAY), and which a CLSE from either side ends. Written from that description.
 *
 * Threads: the listener (bind, accept; a follower's bind tried again every two seconds), one reader for each connection,
 * which hands payloads to streams and never waits for a service, and one for each stream's service. The sockets are the
 * host's (never blocking): a thread that must wait for one waits as the layer's own descriptors wait (mg_fd_wait_locked),
 * woken by the host's notice that some socket changed.
 */
#include "mg_adb_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../mg_core.h"
#include "../run/mg_run.h"

#define A_SYNC 0x434e5953u
#define A_CNXN 0x4e584e43u
#define A_OPEN 0x4e45504fu
#define A_OKAY 0x59414b4fu
#define A_CLSE 0x45534c43u
#define A_WRTE 0x45545257u
#define A_AUTH 0x48545541u
#define A_STLS 0x534c5453u

/* 0x01000001: the checksum is neither made nor checked; a host of 0x01000000 is sent one. */
#define A_VERSION 0x01000001u
#define A_VERSION_MIN 0x01000000u
#define AUTH_TOKEN 1
#define AUTH_SIGNATURE 2
#define AUTH_RSAPUBLICKEY 3
#define TOKEN_SIZE 20
/* What the host may send in one message: Android's is 1 MB; a phone's memory makes it a quarter of that here. */
#define MAX_PAYLOAD (256u * 1024u)
#define DEFAULT_PORT 5555

#define FEATURES "shell_v2,stat_v2,ls_v2,fixed_push_mkdir"

typedef struct conn conn;

struct adb_stream {
    conn *c;
    u32 local, remote;
    char *name;
    u8 *in;                    /* the host's last write, until the service has read it all; NULL: none */
    u32 in_len, in_at;
    bool host_closed;
    bool write_ready;          /* the host has said OKAY to our last write (or to none yet) */
    adb_stream *next;
};

struct conn {
    mg_sock *sock;
    char peer[64];
    mg_lock lock;              /* the streams and everything below */
    mg_cond cond;              /* broadcast on every change */
    mg_lock send_lock;         /* one message at a time on the socket */
    bool dead;
    bool authorized;
    bool asked;                /* a key of this connection's was put to the user */
    u32 version, max_payload;
    u32 next_local;
    int services;              /* streams whose service thread runs */
    adb_stream *streams;
    u8 token[TOKEN_SIZE];
    u32 failed_signatures;
    conn *next;
};

static struct {
    mg_lock lock;
    mg_cond cond;
    bool running, stopping;
    mg_adbd_options opt;
    char *keys_path;
    mg_thread *listener;
    mg_sock *listening;
    volatile i32 port;
    conn *conns;
    mg_lock ask_lock;          /* one question to the user at a time */
} D = { MG_LOCK_INIT, MG_COND_INIT, false, false, { 0 }, NULL, NULL, NULL, 0, NULL, MG_LOCK_INIT };

const mg_adbd_options *adb_options(void) { return &D.opt; }
int mg_adbd_port(void) { return (int)D.port; }

/* ------------------------------------------------------------------------------------------------------ sockets */

/* Waits until the socket says one of `what` (or an error, or its end), or `ns` passed. */
static void sock_wait(mg_sock *s, int what, u64 ns)
{
    mg_fd_lock();
    if (!(mg_sock_ready(s) & (what | MG_SOCK_ERR | MG_SOCK_HUP))) mg_fd_wait_locked(ns);
    mg_fd_unlock();
}

static bool sock_send_all(mg_sock *s, const void *buf, size_t n)
{
    const u8 *p = (const u8 *)buf;
    while (n) {
        int err = 0;
        i32 r = mg_sock_send(s, p, n > 0x100000 ? 0x100000 : (u32)n, 0, NULL, &err);
        if (r > 0) {
            p += r;
            n -= (size_t)r;
        } else if (r < 0 && err == MG_NE_AGAIN) {
            sock_wait(s, MG_SOCK_OUT, 200000000ull);
        } else {
            return false;
        }
    }
    return true;
}

/* Exactly n bytes, or false at the stream's end, an error, or the daemon's stop. */
static bool sock_recv_all(mg_sock *s, void *buf, size_t n)
{
    u8 *p = (u8 *)buf;
    while (n) {
        int err = 0;
        i32 r = mg_sock_recv(s, p, n > 0x100000 ? 0x100000 : (u32)n, 0, NULL, NULL, &err);
        if (r > 0) {
            p += r;
            n -= (size_t)r;
        } else if (r < 0 && err == MG_NE_AGAIN) {
            if (D.stopping) return false;
            sock_wait(s, MG_SOCK_IN, 200000000ull);
        } else {
            return false;
        }
    }
    return true;
}

static void say_addr(const mg_sockaddr *a, char *out, size_t cap)
{
    if (a->family == MG_AF_INET6) {
        static const u8 mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
        if (!memcmp(a->addr, mapped, 12)) {
            snprintf(out, cap, "%u.%u.%u.%u:%u", a->addr[12], a->addr[13], a->addr[14], a->addr[15], a->port);
            return;
        }
        snprintf(out, cap, "[%x:%x:...:%x]:%u", a->addr[0] << 8 | a->addr[1], a->addr[2] << 8 | a->addr[3], a->addr[14] << 8 | a->addr[15], a->port);
        return;
    }
    snprintf(out, cap, "%u.%u.%u.%u:%u", a->addr[0], a->addr[1], a->addr[2], a->addr[3], a->port);
}

/* ------------------------------------------------------------------------------------------------------ messages */

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}
static u32 get32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/* A message to the host. False when the connection is gone (and it is then marked so). */
static bool send_msg(conn *c, u32 cmd, u32 a0, u32 a1, const void *data, u32 len)
{
    u8 h[24];
    u32 sum = 0, i;
    bool ok;
    /* (A host of the first version checks the sum of the payload's bytes; later ones neither make nor check it.) */
    if (c->version < A_VERSION)
        for (i = 0; i < len; i++) sum += ((const u8 *)data)[i];
    put32(h, cmd);
    put32(h + 4, a0);
    put32(h + 8, a1);
    put32(h + 12, len);
    put32(h + 16, sum);
    put32(h + 20, cmd ^ 0xffffffffu);
    mg_lock_acquire(&c->send_lock);
    ok = !c->dead && sock_send_all(c->sock, h, 24) && (!len || sock_send_all(c->sock, data, len));
    mg_lock_release(&c->send_lock);
    if (!ok) {
        mg_lock_acquire(&c->lock);
        c->dead = true;
        mg_cond_broadcast(&c->cond);
        mg_lock_release(&c->lock);
    }
    return ok;
}

/* ------------------------------------------------------------------------------------------------------ streams */

static bool gone_locked(const adb_stream *s) { return s->host_closed || s->c->dead || D.stopping; }

bool adb_stream_gone(adb_stream *s)
{
    bool g;
    mg_lock_acquire(&s->c->lock);
    g = gone_locked(s) && !s->in;
    mg_lock_release(&s->c->lock);
    return g;
}

bool adb_stream_write(adb_stream *s, const void *buf, size_t n)
{
    conn *c = s->c;
    const u8 *p = (const u8 *)buf;
    while (n) {
        u32 chunk = n > c->max_payload ? c->max_payload : (u32)n;
        mg_lock_acquire(&c->lock);
        while (!s->write_ready && !gone_locked(s)) mg_cond_wait_ns(&c->cond, &c->lock, 500000000ull);
        if (gone_locked(s)) {
            mg_lock_release(&c->lock);
            return false;
        }
        s->write_ready = false;
        mg_lock_release(&c->lock);
        if (!send_msg(c, A_WRTE, s->local, s->remote, p, chunk)) return false;
        p += chunk;
        n -= chunk;
    }
    return true;
}

bool adb_stream_wait_input(adb_stream *s, u64 ns)
{
    conn *c = s->c;
    bool ready;
    mg_lock_acquire(&c->lock);
    if (!s->in && !gone_locked(s)) mg_cond_wait_ns(&c->cond, &c->lock, ns);
    ready = s->in || gone_locked(s);
    mg_lock_release(&c->lock);
    return ready;
}

size_t adb_stream_read(adb_stream *s, void *buf, size_t n)
{
    conn *c = s->c;
    size_t k = 0;
    bool consumed = false;
    mg_lock_acquire(&c->lock);
    while (!s->in && !gone_locked(s)) mg_cond_wait_ns(&c->cond, &c->lock, 500000000ull);
    if (s->in) {
        k = s->in_len - s->in_at;
        if (k > n) k = n;
        memcpy(buf, s->in + s->in_at, k);
        s->in_at += (u32)k;
        if (s->in_at >= s->in_len) {
            free(s->in);
            s->in = NULL;
            consumed = true;
        }
    }
    mg_lock_release(&c->lock);
    /* The host sends the next write only once this one is taken. */
    if (consumed && !adb_stream_gone(s)) send_msg(c, A_OKAY, s->local, s->remote, NULL, 0);
    return k;
}

bool adb_stream_read_full(adb_stream *s, void *buf, size_t n)
{
    u8 *p = (u8 *)buf;
    while (n) {
        size_t k = adb_stream_read(s, p, n);
        if (!k) return false;
        p += k;
        n -= k;
    }
    return true;
}

static adb_stream *find_stream(conn *c, u32 local)
{
    adb_stream *s;
    for (s = c->streams; s; s = s->next)
        if (s->local == local) return s;
    return NULL;
}

/* ------------------------------------------------------------------------------------------------------ services */

/* `tcp:<port>` (adb forward tcp:X tcp:Y): a connection to the phone's own 127.0.0.1:<port>, both ways. */
typedef struct pump {
    adb_stream *s;
    mg_sock *sock;
    volatile i32 done;
} pump;

static void MG_HOSTCB pump_from_socket(void *arg)
{
    pump *p = (pump *)arg;
    u8 *buf = (u8 *)mg_alloc(64 * 1024);
    for (;;) {
        int err = 0;
        i32 r = mg_sock_recv(p->sock, buf, 64 * 1024, 0, NULL, NULL, &err);
        if (r > 0) {
            if (!adb_stream_write(p->s, buf, (size_t)r)) break;
        } else if (r < 0 && err == MG_NE_AGAIN) {
            if (adb_stream_gone(p->s)) break;
            sock_wait(p->sock, MG_SOCK_IN, 200000000ull);
        } else {
            break;
        }
    }
    free(buf);
    mg_atomic_xchg(&p->done, 1);
}

static void service_tcp(adb_stream *s, const char *spec)
{
    mg_sockaddr a;
    mg_sock *sock;
    int err = 0;
    char *end;
    long port = strtol(spec, &end, 10);
    pump p;
    mg_thread *t;
    u8 *buf;
    memset(&a, 0, sizeof(a));
    a.family = MG_AF_INET;
    a.addr[0] = 127;
    a.addr[3] = 1;
    if (port <= 0 || port > 65535 || (*end && *end != ':')) return;
    a.port = (u16)port;
    sock = mg_sock_open(MG_AF_INET, MG_SOCK_STREAM, 6, &err);
    if (!sock) return;
    if (!mg_sock_connect(sock, &a, &err)) {
        u64 until = mg_time_monotonic_ns() + 5000000000ull;
        while (err == MG_NE_INPROGRESS || err == MG_NE_AGAIN || err == MG_NE_ALREADY) {
            int ready = mg_sock_ready(sock);
            if (ready & (MG_SOCK_OUT | MG_SOCK_ERR | MG_SOCK_HUP)) {
                err = mg_sock_error(sock);
                break;
            }
            if (mg_time_monotonic_ns() > until) {
                err = MG_NE_TIMEDOUT;
                break;
            }
            sock_wait(sock, MG_SOCK_OUT, 200000000ull);
        }
        if (err) {
            mg_info("adb: tcp:%ld could not be reached in the phone (error %d)", port, err);
            mg_sock_close(sock);
            return;
        }
    }
    send_msg(s->c, A_OKAY, s->local, s->remote, NULL, 0);
    p.s = s;
    p.sock = sock;
    p.done = 0;
    t = mg_thread_start(pump_from_socket, &p, 128 * 1024, "adb tcp");
    buf = (u8 *)mg_alloc(64 * 1024);
    for (;;) {
        size_t n;
        if (p.done) break;
        if (!adb_stream_wait_input(s, 200000000ull)) continue;
        n = adb_stream_read(s, buf, 64 * 1024);
        if (!n || !sock_send_all(sock, buf, n)) break;
    }
    free(buf);
    mg_sock_shutdown(sock, 2, &err);
    if (t) mg_thread_join(t);
    mg_sock_close(sock);
}

static bool starts(const char *s, const char *prefix) { return !strncmp(s, prefix, strlen(prefix)); }

static void MG_HOSTCB service_main(void *arg)
{
    adb_stream *s = (adb_stream *)arg;
    conn *c = s->c;
    adb_stream **pp;
    bool known = true;
    mg_info("adb: %s opens \"%s\"", c->peer, s->name);
    if (starts(s->name, "shell:") || starts(s->name, "shell,") || starts(s->name, "exec:")) {
        send_msg(c, A_OKAY, s->local, s->remote, NULL, 0);
        adb_service_shell(s, s->name);
    } else if (!strcmp(s->name, "sync:")) {
        send_msg(c, A_OKAY, s->local, s->remote, NULL, 0);
        adb_service_sync(s);
    } else if (starts(s->name, "tcp:")) {
        service_tcp(s, s->name + 4);
    } else {
        known = false;
    }
    if (!known) mg_info("adb: no service \"%s\" here (closed, as adbd closes an unknown one)", s->name);
    mg_lock_acquire(&c->lock);
    /* An OPEN refused is closed with our id 0; a stream that ran is closed with its own, unless the host closed it first. */
    if (!c->dead && !s->host_closed) {
        u32 local = known ? s->local : 0;
        mg_lock_release(&c->lock);
        send_msg(c, A_CLSE, local, s->remote, NULL, 0);
        mg_lock_acquire(&c->lock);
    }
    for (pp = &c->streams; *pp; pp = &(*pp)->next) {
        if (*pp == s) {
            *pp = s->next;
            break;
        }
    }
    c->services--;
    mg_cond_broadcast(&c->cond);
    mg_lock_release(&c->lock);
    free(s->in);
    free(s->name);
    free(s);
}

/* ------------------------------------------------------------------------------------------------------ authorization */

/* Whether one of the allowed keys signed the token so. */
static bool signed_by_allowed(const u8 *token, const u8 *sig, u32 len)
{
    size_t size = 0;
    u8 *file = D.keys_path ? mg_file_read_all(D.keys_path, &size) : NULL;
    char *line, *next;
    bool ok = false;
    if (!file) return false;
    for (line = (char *)file; line && *line && !ok; line = next) {
        mg_adb_rsa_key k;
        size_t n;
        next = strchr(line, '\n');
        n = next ? (size_t)(next - line) : strlen(line);
        if (next) next++;
        if (n > 0 && mg_adb_rsa_parse(line, n, &k)) ok = mg_adb_rsa_verify(&k, token, TOKEN_SIZE, sig, len);
    }
    free(file);
    return ok;
}

static void keep_key(const char *key, size_t len)
{
    char *dir;
    mg_file *f;
    int err = 0;
    if (!D.keys_path) return;
    dir = mg_strdup(D.keys_path);
    if (strrchr(dir, '/')) *strrchr(dir, '/') = 0;
    mg_path_mkdirs(dir);
    free(dir);
    f = mg_file_open(D.keys_path, MG_O_WRITE | MG_O_CREATE | MG_O_APPEND, &err);
    if (!f) {
        mg_warn("adb: the allowed key could not be kept in %s (error %d): it is allowed for this connection alone", D.keys_path, err);
        return;
    }
    mg_file_seek(f, 0, 2, &err);
    mg_file_write(f, key, len, &err);
    mg_file_write(f, "\n", 1, &err);
    mg_file_close(f);
}

static void send_token(conn *c)
{
    mg_random(c->token, TOKEN_SIZE);
    send_msg(c, A_AUTH, AUTH_TOKEN, 0, c->token, TOKEN_SIZE);
}

static const char *prop_or(const char *name, const char *fallback)
{
    const char *v = mg_sysprop(name);
    return v && v[0] ? v : fallback;
}

static void send_banner(conn *c)
{
    char banner[512];
    int n = snprintf(banner, sizeof(banner), "device::ro.product.name=%s;ro.product.model=%s;ro.product.device=%s;features=" FEATURES,
                     prop_or("ro.product.name", "megler"), prop_or("ro.product.model", "Megler"), prop_or("ro.product.device", "megler"));
    if (n < 0 || n >= (int)sizeof(banner)) n = (int)sizeof(banner) - 1;
    send_msg(c, A_CNXN, A_VERSION, MAX_PAYLOAD, banner, (u32)n);
}

/* A host's public key, not allowed yet: the user is asked. */
static void ask_about_key(conn *c, const u8 *payload, u32 len)
{
    char *text = (char *)mg_alloc(len + 1);
    const char *comment;
    char fingerprint[48];
    mg_adb_rsa_key k;
    size_t keylen;
    int answer = MG_ADBD_KEY_REFUSED;
    memcpy(text, payload, len);
    text[len] = 0;
    keylen = strcspn(text, " \t\r\n");
    comment = text[keylen] ? text + keylen + 1 : "";
    if (!mg_adb_rsa_parse(text, keylen, &k) || !mg_adb_key_fingerprint(text, keylen, fingerprint)) {
        mg_warn("adb: %s sent a key that is not one of adb's (%u bytes): refused", c->peer, (unsigned)len);
        free(text);
        return;
    }
    if (c->asked) {
        free(text);
        return;
    }
    c->asked = true;
    mg_info("adb: %s asks to debug with a key not allowed yet: %s (%s)", c->peer, fingerprint, comment);
    mg_lock_acquire(&D.ask_lock);
    if (D.opt.ask_key) answer = D.opt.ask_key(D.opt.ask_user, fingerprint, comment);
    mg_lock_release(&D.ask_lock);
    if (answer == MG_ADBD_KEY_ALLOWED || answer == MG_ADBD_KEY_ALLOWED_ONCE) {
        mg_info("adb: the user allowed %s's key %s%s", c->peer, fingerprint, answer == MG_ADBD_KEY_ALLOWED ? ", always" : ", this once");
        if (answer == MG_ADBD_KEY_ALLOWED) keep_key(text, strlen(text));
        c->authorized = true;
        send_banner(c);
    } else {
        mg_info("adb: the key %s was not allowed%s: %s stays unauthorized", fingerprint, D.opt.ask_key ? "" : " (nobody to ask)", c->peer);
    }
    free(text);
}

/* ------------------------------------------------------------------------------------------------------ a connection */

static void handle(conn *c, u32 cmd, u32 a0, u32 a1, u8 *payload, u32 len)
{
    adb_stream *s;
    switch (cmd) {
    case A_CNXN:
        c->version = a0 < A_VERSION ? a0 : A_VERSION;
        c->max_payload = a1 < MAX_PAYLOAD ? a1 : MAX_PAYLOAD;
        if (c->max_payload < 4096) c->max_payload = 4096;
        if (c->authorized) send_banner(c);
        else send_token(c);
        break;
    case A_AUTH:
        if (c->authorized) break;
        if (a0 == AUTH_SIGNATURE) {
            if (signed_by_allowed(c->token, payload, len)) {
                mg_info("adb: %s is authorized by an allowed key", c->peer);
                c->authorized = true;
                send_banner(c);
            } else {
                /* As adbd: a host whose signatures fail waits before its next token (it tries each of its keys in turn). */
                if (++c->failed_signatures > 3) mg_sleep_ns(1000000000ull);
                send_token(c);
            }
        } else if (a0 == AUTH_RSAPUBLICKEY) {
            ask_about_key(c, payload, len);
        }
        break;
    case A_OPEN:
        if (!c->authorized || !len) break;
        s = (adb_stream *)mg_alloc(sizeof(*s));
        memset(s, 0, sizeof(*s));
        s->c = c;
        s->remote = a0;
        s->name = (char *)mg_alloc(len + 1);
        memcpy(s->name, payload, len);
        s->name[len] = 0;
        s->write_ready = true;
        mg_lock_acquire(&c->lock);
        s->local = ++c->next_local;
        if (!s->local) s->local = ++c->next_local;
        s->next = c->streams;
        c->streams = s;
        c->services++;
        mg_lock_release(&c->lock);
        {
            mg_thread *t = mg_thread_start(service_main, s, 256 * 1024, "adb service");
            if (t) {
                mg_thread_detach(t);
            } else {
                adb_stream **pp;
                send_msg(c, A_CLSE, 0, a0, NULL, 0);
                mg_lock_acquire(&c->lock);
                for (pp = &c->streams; *pp; pp = &(*pp)->next)
                    if (*pp == s) {
                        *pp = s->next;
                        break;
                    }
                c->services--;
                mg_lock_release(&c->lock);
                free(s->name);
                free(s);
            }
        }
        break;
    case A_WRTE:
        if (!c->authorized) break;
        mg_lock_acquire(&c->lock);
        s = find_stream(c, a1);
        if (s && !s->host_closed) {
            if (!s->in) {
                s->in = payload;
                s->in_len = len;
                s->in_at = 0;
                payload = NULL;
            } else {
                /* (A host that writes again before our OKAY: kept all the same, after what is there.) */
                s->in = (u8 *)mg_realloc(s->in, s->in_len + len);
                memcpy(s->in + s->in_len, payload, len);
                s->in_len += len;
            }
            mg_cond_broadcast(&c->cond);
        }
        mg_lock_release(&c->lock);
        if (!s) send_msg(c, A_CLSE, 0, a0, NULL, 0);
        if (s && !len) send_msg(c, A_OKAY, a1, a0, NULL, 0);
        break;
    case A_OKAY:
        mg_lock_acquire(&c->lock);
        s = find_stream(c, a1);
        if (s) {
            s->remote = a0;
            s->write_ready = true;
            mg_cond_broadcast(&c->cond);
        }
        mg_lock_release(&c->lock);
        break;
    case A_CLSE:
        mg_lock_acquire(&c->lock);
        s = find_stream(c, a1);
        if (s) {
            s->host_closed = true;
            mg_cond_broadcast(&c->cond);
        }
        mg_lock_release(&c->lock);
        break;
    default:
        break;
    }
    free(payload);
}

static void MG_HOSTCB conn_main(void *arg)
{
    conn *c = (conn *)arg;
    conn **pp;
    int err = 0;
    mg_info("adb: a connection from %s", c->peer);
    for (;;) {
        u8 h[24], *payload = NULL;
        u32 cmd, len;
        if (!sock_recv_all(c->sock, h, 24)) break;
        cmd = get32(h);
        len = get32(h + 12);
        if (get32(h + 20) != (cmd ^ 0xffffffffu) || len > MAX_PAYLOAD) {
            mg_warn("adb: %s sent what is not adb's protocol (a command %08x of %u bytes): the connection is ended", c->peer, cmd, len);
            break;
        }
        if (len) {
            payload = (u8 *)mg_alloc(len);
            if (!sock_recv_all(c->sock, payload, len)) {
                free(payload);
                break;
            }
        }
        handle(c, cmd, get32(h + 4), get32(h + 8), payload, len);
        if (c->dead) break;
    }
    /* The end: every service is told, and the connection waits for them before it lets its socket go. */
    mg_lock_acquire(&c->lock);
    c->dead = true;
    mg_cond_broadcast(&c->cond);
    mg_lock_release(&c->lock);
    mg_sock_shutdown(c->sock, 2, &err);
    mg_lock_acquire(&c->lock);
    while (c->services) mg_cond_wait_ns(&c->cond, &c->lock, 200000000ull);
    mg_lock_release(&c->lock);
    mg_info("adb: %s is gone", c->peer);
    mg_sock_close(c->sock);
    mg_lock_acquire(&D.lock);
    for (pp = &D.conns; *pp; pp = &(*pp)->next) {
        if (*pp == c) {
            *pp = c->next;
            break;
        }
    }
    mg_cond_broadcast(&D.cond);
    mg_lock_release(&D.lock);
    free(c);
}

/* ------------------------------------------------------------------------------------------------------ listening */

static mg_sock *try_listen(int port, bool loopback_only, int *bound)
{
    mg_sockaddr a;
    mg_sock *s;
    int err = 0;
    memset(&a, 0, sizeof(a));
    a.port = (u16)(port < 0 ? 0 : port);
    if (loopback_only) {
        a.family = MG_AF_INET;
        a.addr[0] = 127;
        a.addr[3] = 1;
        s = mg_sock_open(MG_AF_INET, MG_SOCK_STREAM, 6, &err);
    } else {
        /* IPv6's wildcard with V6ONLY off takes IPv4's connections too; where there is no IPv6, IPv4's. */
        a.family = MG_AF_INET6;
        s = mg_sock_open(MG_AF_INET6, MG_SOCK_STREAM, 6, &err);
        if (s) mg_sock_set(s, MG_IPV6_V6ONLY, 0, &err);
        if (!s) {
            a.family = MG_AF_INET;
            s = mg_sock_open(MG_AF_INET, MG_SOCK_STREAM, 6, &err);
        }
    }
    if (!s) return NULL;
    if (!mg_sock_bind(s, &a, &err) || !mg_sock_listen(s, 8, &err)) {
        mg_sock_close(s);
        *bound = -err;
        return NULL;
    }
    if (mg_sock_name(s, false, &a, &err)) *bound = a.port;
    return s;
}

/* Every connection ended (USB debugging switched off, the keys revoked, the daemon stopped); their threads end by themselves. */
static void end_connections(void)
{
    conn *c;
    int err = 0;
    mg_lock_acquire(&D.lock);
    for (c = D.conns; c; c = c->next) {
        mg_lock_acquire(&c->lock);
        c->dead = true;
        mg_cond_broadcast(&c->cond);
        mg_lock_release(&c->lock);
        mg_sock_shutdown(c->sock, 2, &err);
    }
    mg_lock_release(&D.lock);
    mg_fd_lock();
    mg_fd_notify_locked();
    mg_fd_unlock();
}

/*
 * Whether USB debugging is on: adb_enabled=1 in the shared switches' file (Settings.Global, android/provider/Settings.java),
 * read again when its size or time changed, or when this process wrote it (mg_adbd_setting_changed). Always on without one.
 */
static volatile i32 g_setting_changed;
static bool debugging_on(void)
{
    static mg_stat seen;
    static bool on, read_once;
    mg_stat st;
    size_t size = 0;
    u8 *text;
    if (!D.opt.enabled_file) return true;
    if (!mg_path_stat(D.opt.enabled_file, &st, NULL)) {
        memset(&seen, 0, sizeof(seen));
        read_once = true;
        mg_atomic_xchg(&g_setting_changed, 0);
        return on = false;
    }
    /*
     * (A time of the last two seconds says nothing: a file system that keeps times to the second -- iOS 6's HFS+ -- gives two
     * writes of the same size within one second the same one, and "adb_enabled=0" is as long as "adb_enabled=1".)
     */
    if (read_once && !mg_atomic_xchg(&g_setting_changed, 0) && st.size == seen.size && st.mtime_ns == seen.mtime_ns && st.id == seen.id &&
        (i64)(mg_time_realtime_ns() - (u64)st.mtime_ns) > 2000000000ll)
        return on;
    seen = st;
    read_once = true;
    text = mg_file_read_all(D.opt.enabled_file, &size);
    on = false;
    if (text) {
        const char *p = strstr((const char *)text, "adb_enabled=");
        on = p && (p == (const char *)text || p[-1] == '\n') && p[12] == '1';
        free(text);
    }
    return on;
}

void mg_adbd_setting_changed(void) { mg_atomic_xchg(&g_setting_changed, 1); }

void mg_adbd_clear_keys(void)
{
    int err = 0;
    if (D.keys_path && mg_path_remove(D.keys_path, &err)) mg_info("adb: USB debugging's authorizations revoked: every computer's key is forgotten");
    else mg_info("adb: USB debugging's authorizations revoked (there were none kept)");
    end_connections();
}

/* Waits up to `ms` milliseconds, in steps, while the daemon is not stopping. */
static void pause_ms(int ms)
{
    for (; ms > 0 && !D.stopping && !g_setting_changed; ms -= 100) mg_sleep_ns(100000000ull);
}

static void accept_one(mg_sock *s, const mg_sockaddr *peer)
{
    conn *c = (conn *)mg_alloc(sizeof(*c));
    mg_thread *t;
    int err = 0;
    memset(c, 0, sizeof(*c));
    c->sock = s;
    say_addr(peer, c->peer, sizeof(c->peer));
    mg_lock_init(&c->lock);
    mg_cond_init(&c->cond);
    mg_lock_init(&c->send_lock);
    c->version = A_VERSION_MIN;
    c->max_payload = 4096;
    mg_sock_set(s, MG_TCP_NODELAY, 1, &err);
    mg_lock_acquire(&D.lock);
    c->next = D.conns;
    D.conns = c;
    mg_lock_release(&D.lock);
    t = mg_thread_start(conn_main, c, 128 * 1024, "adb connection");
    if (t) {
        mg_thread_detach(t);
    } else {
        mg_lock_acquire(&D.lock);
        D.conns = c->next;
        mg_lock_release(&D.lock);
        mg_sock_close(s);
        free(c);
    }
}

static void MG_HOSTCB listener_main(void *arg)
{
    bool said_held = false, said_off = false, logging = false;
    (void)arg;
    while (!D.stopping) {
        int bound = 0;
        mg_sock *l;
        u64 next_look;
        if (!debugging_on()) {
            if (!said_off) {
                mg_info("adb: USB debugging is off (Developer options): nothing listens");
                said_off = true;
            }
            pause_ms(500);
            continue;
        }
        said_off = false;
        /* The ring of the log from the first time debugging is on: logcat shows what came since. */
        if (!logging) {
            adb_log_start();
            logging = true;
        }
        l = try_listen(D.opt.port, D.opt.loopback_only, &bound);
        if (!l) {
            if (!said_held) {
                mg_info("adb: port %d is held by another process (error %d): this one tries again every two seconds", D.opt.port, -bound);
                said_held = true;
            }
            pause_ms(2000);
            continue;
        }
        said_held = false;
        mg_lock_acquire(&D.lock);
        D.listening = l;
        mg_lock_release(&D.lock);
        mg_atomic_xchg(&D.port, bound);
        mg_info("adb: USB debugging is on: listening on port %d (%s): adb connect <this machine's address>:%d", bound,
                D.opt.loopback_only ? "127.0.0.1 alone" : "every interface", bound);
        next_look = mg_time_monotonic_ns() + 500000000ull;
        while (!D.stopping) {
            mg_sockaddr peer;
            int err = 0;
            mg_sock *s;
            if (mg_time_monotonic_ns() >= next_look || g_setting_changed) {
                next_look = mg_time_monotonic_ns() + 500000000ull;
                if (!debugging_on()) {
                    mg_info("adb: USB debugging was turned off: the port is let go and every connection ended");
                    end_connections();
                    break;
                }
            }
            s = mg_sock_accept(l, &peer, &err);
            if (s) accept_one(s, &peer);
            else if (err == MG_NE_AGAIN) sock_wait(l, MG_SOCK_IN, 200000000ull);
            else {
                mg_warn("adb: the port's socket failed (error %d): listening again", err);
                break;
            }
        }
        mg_lock_acquire(&D.lock);
        D.listening = NULL;
        mg_lock_release(&D.lock);
        mg_atomic_xchg(&D.port, 0);
        mg_sock_close(l);
    }
    if (logging) adb_log_stop();
}

bool mg_adbd_start(const mg_adbd_options *o)
{
    mg_lock_acquire(&D.lock);
    if (D.running) {
        mg_lock_release(&D.lock);
        return false;
    }
    D.running = true;
    D.stopping = false;
    D.opt = *o;
    if (!D.opt.port) D.opt.port = DEFAULT_PORT;
    D.opt.package = o->package ? mg_strdup(o->package) : NULL;
    D.opt.apps_dir = o->apps_dir ? mg_strdup(o->apps_dir) : NULL;
    D.opt.enabled_file = o->enabled_file ? mg_strdup(o->enabled_file) : NULL;
    free(D.keys_path);
    D.keys_path = o->keys_path ? mg_strdup(o->keys_path) : mg_sprintf("%s/adb/adb_keys", megler_storage_dir());
    D.opt.keys_path = D.keys_path;
    mg_lock_release(&D.lock);
    /* The host's notice of a socket's change, which the waits here go by (the layer's sockets start it with their first). */
    mg_sock_set_notify(mg_fd_notify);
    D.listener = mg_thread_start(listener_main, NULL, 128 * 1024, "adb listener");
    if (!D.listener) {
        mg_lock_acquire(&D.lock);
        D.running = false;
        mg_lock_release(&D.lock);
        return false;
    }
    return true;
}

void mg_adbd_stop(void)
{
    mg_lock_acquire(&D.lock);
    if (!D.running) {
        mg_lock_release(&D.lock);
        return;
    }
    D.stopping = true;
    mg_lock_release(&D.lock);
    end_connections();
    mg_thread_join(D.listener);
    D.listener = NULL;
    mg_lock_acquire(&D.lock);
    while (D.conns) mg_cond_wait_ns(&D.cond, &D.lock, 200000000ull);
    D.running = false;
    mg_lock_release(&D.lock);
    free((char *)D.opt.package);
    free((char *)D.opt.apps_dir);
    free((char *)D.opt.enabled_file);
    D.opt.package = D.opt.apps_dir = D.opt.enabled_file = NULL;
}

/* ------------------------------------------------------------------------------------------------------ for megler_run */

void mg_adbd_start_for_app(const char *package, const char *apps_dir, int (*ask_key)(void *user, const char *fingerprint, const char *comment), void *ask_user,
                           bool (*install_apk)(void *user, const char *host_path, const char *name), void *install_user)
{
    mg_adbd_options o;
    char *file;
    /* With no apps folder there are no switches every app shares, and nobody to turn debugging on: no daemon. */
    if (!apps_dir || !apps_dir[0]) return;
    /* (The phone's settings every app shares, Settings.Global's among them: defaults.ini, android/provider/Settings.java.) */
    file = mg_sprintf("%s/defaults.ini", apps_dir);
    memset(&o, 0, sizeof(o));
    o.ask_key = ask_key;
    o.ask_user = ask_user;
    o.package = package;
    o.apps_dir = apps_dir;
    o.enabled_file = file;
    o.install_apk = install_apk;
    o.install_user = install_user;
    mg_adbd_start(&o);
    free(file);
}

/* ------------------------------------------------------------------------------------------------------ paths */

char *adb_path_join(const char *cwd, const char *path)
{
    size_t cap = strlen(cwd ? cwd : "/") + strlen(path ? path : "") + 3, n = 0;
    char *whole = (char *)mg_alloc(cap), *out = (char *)mg_alloc(cap), *part, *next;
    if (path && path[0] == '/') snprintf(whole, cap, "%s", path);
    else snprintf(whole, cap, "%s/%s", cwd && cwd[0] ? cwd : "/", path ? path : "");
    out[0] = 0;
    for (part = whole; part; part = next) {
        next = strchr(part, '/');
        if (next) *next++ = 0;
        if (!part[0] || !strcmp(part, ".")) continue;
        if (!strcmp(part, "..")) {
            while (n > 0 && out[n - 1] != '/') n--;
            if (n > 0) n--;
            out[n] = 0;
            continue;
        }
        n += (size_t)snprintf(out + n, cap - n, "/%s", part);
    }
    if (!n) snprintf(out, cap, "/");
    free(whole);
    return out;
}

char *adb_host_path(const char *guest) { return mg_fs_host_path(guest); }

int adb_errno_of(int host_err)
{
    switch (host_err) {
    case MG_E_NOENT: return 2;
    case MG_E_ACCESS: return 13;
    case MG_E_EXIST: return 17;
    case MG_E_NOTDIR: return 20;
    case MG_E_ISDIR: return 21;
    case MG_E_INVAL: return 22;
    case MG_E_NOSPC: return 28;
    case MG_E_NOTEMPTY: return 39;
    case MG_E_BUSY: return 16;
    case MG_E_XDEV: return 18;
    default: return 5;
    }
}

const char *adb_strerror(int e)
{
    switch (e) {
    case 2: return "No such file or directory";
    case 13: return "Permission denied";
    case 17: return "File exists";
    case 20: return "Not a directory";
    case 21: return "Is a directory";
    case 22: return "Invalid argument";
    case 28: return "No space left on device";
    case 39: return "Directory not empty";
    case 16: return "Device or resource busy";
    case 18: return "Cross-device link";
    case 30: return "Read-only file system";
    default: return "I/O error";
    }
}
