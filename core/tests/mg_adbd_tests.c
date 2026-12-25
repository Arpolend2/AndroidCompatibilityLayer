/*
 * The adb daemon (docs/ADB.md), tried on this machine's loopback with a client of the tests' own that speaks as adb's host
 * does: its messages, its key's authorization, shell_v2, sync, logcat and a forwarded port. Nothing leaves the machine.
 *
 * And mg_tests --adbd: the daemon alone in a process, for the real adb.exe to connect to.
 */
#include "mg_adbd_tests.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/adb/mg_adbd.h"
#include "../src/bionic/mg_bionic.h"
#include "../src/bionic/mg_fd.h"
#include "../src/host/mg_host.h"
#include "../src/mg_base.h"

static int t_checks, t_failed;
static mg_test_sink t_sink;
static void *t_sink_user;

static void say(const char *fmt, ...)
{
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (t_sink) t_sink(line, t_sink_user);
    else {
        fputs(line, stdout);
        fputc('\n', stdout);
        fflush(stdout);
    }
}

#define CHECK(cond)                                                  \
    do {                                                             \
        t_checks++;                                                  \
        if (!(cond)) {                                               \
            t_failed++;                                              \
            say("  FAIL %s:%d: %s", __FILE__, __LINE__, #cond);      \
        }                                                            \
    } while (0)

/* A key made for these tests alone (RSA 2048, e 65537): its modulus and private exponent, big-endian. */
static const u8 k_test_n[256] = {
    0xed, 0x06, 0x8d, 0x80, 0x1d, 0x78, 0xe3, 0xdd, 0x9b, 0xf6, 0xf4, 0x9b, 0xe7, 0xdd, 0x49, 0x69,
    0xb6, 0xe5, 0x5e, 0x96, 0xf8, 0x57, 0xe6, 0x2c, 0x6a, 0x15, 0x79, 0xfd, 0xa3, 0xd8, 0xa1, 0x9b,
    0xd4, 0x42, 0xc9, 0xd8, 0xf1, 0x06, 0x10, 0xb4, 0x45, 0xae, 0x4b, 0x4e, 0xfa, 0x73, 0xf8, 0xc9,
    0x17, 0xc8, 0x5f, 0x14, 0xd0, 0x6f, 0xb9, 0x37, 0x0d, 0xc1, 0x0d, 0x75, 0x68, 0x99, 0x41, 0x75,
    0x90, 0x8a, 0x79, 0x4c, 0x9e, 0x9f, 0x3d, 0x5b, 0x1e, 0xd1, 0x23, 0xa5, 0x94, 0xbb, 0x65, 0x8d,
    0x20, 0x00, 0xf5, 0xc9, 0xa7, 0xd7, 0x7b, 0xe4, 0xa3, 0x60, 0x18, 0x81, 0xbc, 0x80, 0x01, 0xc5,
    0x6e, 0x13, 0xfc, 0x89, 0x5e, 0x4e, 0x7c, 0x6c, 0x26, 0x5f, 0xe7, 0x2c, 0x29, 0x7b, 0x49, 0xc2,
    0xaf, 0xaa, 0xe5, 0xf0, 0xee, 0xf6, 0xa6, 0x69, 0x86, 0x80, 0x48, 0x73, 0x84, 0x8c, 0x20, 0xf4,
    0x20, 0x25, 0x60, 0x1c, 0xe2, 0x2c, 0x7d, 0xc7, 0x8c, 0x73, 0x0e, 0xbe, 0xcc, 0x96, 0x4c, 0xb9,
    0x9b, 0xb6, 0x75, 0x94, 0xac, 0x93, 0x33, 0xd9, 0x1d, 0xcf, 0xb8, 0xc4, 0xc3, 0x28, 0xd6, 0xe9,
    0xaf, 0x3a, 0xbf, 0x84, 0x3f, 0xcd, 0x0d, 0x11, 0x21, 0xcb, 0x84, 0x78, 0x20, 0x7c, 0xc4, 0x98,
    0x8a, 0xa8, 0xd0, 0x92, 0x68, 0xc4, 0x8d, 0x48, 0xf8, 0x88, 0xfb, 0x00, 0x0f, 0x71, 0x88, 0xf1,
    0x43, 0x2c, 0x74, 0x2e, 0xa5, 0x63, 0x68, 0xc0, 0x97, 0x77, 0xdf, 0xf4, 0xc9, 0xa9, 0x5d, 0xcb,
    0x79, 0x2c, 0x81, 0x00, 0xb6, 0x64, 0x1f, 0xaf, 0xf8, 0x2a, 0x2a, 0x46, 0x49, 0x68, 0x39, 0xc5,
    0x84, 0x00, 0x2a, 0x29, 0x1a, 0xe6, 0xb4, 0x1c, 0x43, 0xdf, 0x97, 0xe1, 0x9b, 0x72, 0x9b, 0x8e,
    0x9b, 0xe3, 0x76, 0x2a, 0xe2, 0x67, 0x0f, 0xd9, 0x49, 0x42, 0xdf, 0xa1, 0x5f, 0x2d, 0x38, 0xf9,
};
static const u8 k_test_d[256] = {
    0x7e, 0x66, 0x21, 0x2d, 0x72, 0x0a, 0x16, 0xd2, 0x06, 0x2b, 0x33, 0x14, 0xb5, 0x18, 0x4f, 0xde,
    0xfd, 0x36, 0xe2, 0x33, 0x76, 0x2a, 0x41, 0xc7, 0xeb, 0xa6, 0x9a, 0x50, 0x85, 0x80, 0xaf, 0xe6,
    0x0e, 0xd2, 0xb3, 0x1b, 0x6a, 0xa5, 0x06, 0x61, 0x6c, 0x4b, 0x5f, 0x43, 0xb5, 0xd2, 0x04, 0x99,
    0x10, 0x82, 0xbd, 0x19, 0xb7, 0x71, 0xec, 0xfe, 0x8b, 0xea, 0x28, 0x88, 0x35, 0x08, 0x8d, 0x5c,
    0xe9, 0x80, 0xbe, 0xe0, 0xfa, 0x32, 0x07, 0x21, 0x41, 0x94, 0xdc, 0x02, 0xa0, 0x07, 0x33, 0x47,
    0x88, 0x0a, 0x9b, 0x08, 0x37, 0xe6, 0x74, 0xde, 0x5f, 0xb5, 0x8e, 0x3c, 0x19, 0x4e, 0xd6, 0x22,
    0xf7, 0xe9, 0xd6, 0xa1, 0x56, 0xd6, 0x5a, 0x09, 0xbe, 0x89, 0x24, 0x19, 0x6b, 0xe1, 0xa0, 0x5b,
    0x1f, 0x1c, 0xee, 0xd4, 0x86, 0x4a, 0xa8, 0x41, 0xdc, 0x05, 0x2b, 0x1d, 0xd7, 0x50, 0x76, 0xfd,
    0x52, 0x30, 0xf6, 0x85, 0xba, 0x79, 0xd4, 0x26, 0x86, 0x43, 0x43, 0x52, 0x5a, 0xc8, 0x1f, 0x72,
    0x58, 0x08, 0x2a, 0x58, 0x8b, 0x80, 0x54, 0x0e, 0x51, 0x10, 0xf2, 0xd7, 0x91, 0x6c, 0xfa, 0x2b,
    0x8e, 0x82, 0x5a, 0xf0, 0xa9, 0xf3, 0x02, 0x93, 0xf0, 0x31, 0xd1, 0xae, 0xa9, 0x62, 0xb8, 0xa3,
    0x68, 0x98, 0xeb, 0x76, 0x11, 0x7f, 0x68, 0x46, 0xe6, 0x6f, 0xd5, 0x8e, 0xc3, 0x31, 0xbc, 0x76,
    0xc3, 0x22, 0x7d, 0x69, 0xbd, 0x78, 0xc8, 0x3e, 0x0c, 0x07, 0x19, 0x64, 0x93, 0xe7, 0xe6, 0x43,
    0xa9, 0x3c, 0x94, 0xf2, 0x5e, 0xd1, 0xf1, 0xbc, 0x43, 0xe0, 0x88, 0x5b, 0xa7, 0x01, 0xac, 0xd3,
    0xf0, 0xa9, 0x39, 0x75, 0x5b, 0x2c, 0x69, 0xa2, 0x28, 0x0a, 0xbf, 0x54, 0x5d, 0x01, 0x3c, 0x0f,
    0x9c, 0xd6, 0xb8, 0xdc, 0x2d, 0x54, 0x44, 0xb3, 0xf8, 0xb1, 0x9c, 0x4e, 0x3f, 0x30, 0xb0, 0xd1,
};

/* ------------------------------------------------------------------------------------------------------ a client */

#define A_CNXN 0x4e584e43u
#define A_OPEN 0x4e45504fu
#define A_OKAY 0x59414b4fu
#define A_CLSE 0x45534c43u
#define A_WRTE 0x45545257u
#define A_AUTH 0x48545541u

typedef struct cli {
    mg_sock *s;
    u32 max;
    char banner[512];
} cli;

typedef struct msg {
    u32 cmd, a0, a1, len;
    u8 *data;
} msg;

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}
static u32 get32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static bool cli_connect(cli *c, int port)
{
    mg_sockaddr a;
    int err = 0;
    u64 until = mg_time_monotonic_ns() + 5000000000ull;
    memset(c, 0, sizeof(*c));
    memset(&a, 0, sizeof(a));
    a.family = MG_AF_INET;
    a.addr[0] = 127;
    a.addr[3] = 1;
    a.port = (u16)port;
    c->s = mg_sock_open(MG_AF_INET, MG_SOCK_STREAM, 6, &err);
    if (!c->s) return false;
    if (!mg_sock_connect(c->s, &a, &err)) {
        while (err == MG_NE_INPROGRESS || err == MG_NE_AGAIN || err == MG_NE_ALREADY) {
            if (mg_sock_ready(c->s) & (MG_SOCK_OUT | MG_SOCK_ERR | MG_SOCK_HUP)) {
                err = mg_sock_error(c->s);
                break;
            }
            if (mg_time_monotonic_ns() > until) break;
            mg_sleep_ns(1000000);
        }
        if (err) {
            mg_sock_close(c->s);
            c->s = NULL;
            return false;
        }
    }
    c->max = 4096;
    return true;
}

static void cli_close(cli *c)
{
    if (c->s) mg_sock_close(c->s);
    c->s = NULL;
}

static bool cli_send(cli *c, u32 cmd, u32 a0, u32 a1, const void *data, u32 len)
{
    u8 h[24];
    const u8 *p;
    size_t left;
    put32(h, cmd);
    put32(h + 4, a0);
    put32(h + 8, a1);
    put32(h + 12, len);
    put32(h + 16, 0);
    put32(h + 20, cmd ^ 0xffffffffu);
    for (int part = 0; part < 2; part++) {
        p = part ? (const u8 *)data : h;
        left = part ? len : 24;
        while (left) {
            int err = 0;
            i32 r = mg_sock_send(c->s, p, (u32)left, 0, NULL, &err);
            if (r > 0) {
                p += r;
                left -= (size_t)r;
            } else if (r < 0 && err == MG_NE_AGAIN) {
                mg_sleep_ns(1000000);
            } else {
                return false;
            }
        }
    }
    return true;
}

static bool recv_full(cli *c, void *buf, size_t n, u64 until)
{
    u8 *p = (u8 *)buf;
    while (n) {
        int err = 0;
        i32 r = mg_sock_recv(c->s, p, (u32)n, 0, NULL, NULL, &err);
        if (r > 0) {
            p += r;
            n -= (size_t)r;
        } else if (r < 0 && err == MG_NE_AGAIN) {
            if (mg_time_monotonic_ns() > until) return false;
            mg_sleep_ns(1000000);
        } else {
            return false;
        }
    }
    return true;
}

/* The next message, within ms milliseconds; false when none came (m->cmd 0) or the connection ended. */
static bool cli_recv(cli *c, msg *m, int ms)
{
    u8 h[24];
    u64 until = mg_time_monotonic_ns() + (u64)ms * 1000000ull;
    memset(m, 0, sizeof(*m));
    if (!recv_full(c, h, 24, until)) return false;
    m->cmd = get32(h);
    m->a0 = get32(h + 4);
    m->a1 = get32(h + 8);
    m->len = get32(h + 12);
    if (get32(h + 20) != (m->cmd ^ 0xffffffffu) || m->len > (1u << 20)) return false;
    m->data = (u8 *)mg_alloc(m->len + 1);
    if (m->len && !recv_full(c, m->data, m->len, until + 2000000000ull)) return false;
    m->data[m->len] = 0;
    return true;
}

/* The token signed as adb's host signs it: PKCS#1 v1.5, SHA-1's DigestInfo around the token, with the private exponent. */
static void sign(const mg_adb_rsa_key *k, const u8 *d, const u8 *token, u8 sig[256])
{
    static const u8 info[15] = { 0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00, 0x04, 0x14 };
    u8 em[256];
    size_t pad = 256 - 3 - 15 - 20;
    em[0] = 0;
    em[1] = 1;
    memset(em + 2, 0xff, pad);
    em[2 + pad] = 0;
    memcpy(em + 3 + pad, info, 15);
    memcpy(em + 18 + pad, token, 20);
    mg_adb_rsa_modexp(k, em, d, sig);
}

/*
 * CNXN, then the token signed with the test key; the key itself where the signature is not taken and `offer` says so.
 * 1: the daemon's CNXN came; 0: none (unauthorized); -1: the protocol went wrong.
 */
static int cli_handshake(cli *c, const mg_adb_rsa_key *k, bool offer, int wait_ms)
{
    static const char host_banner[] = "host::features=shell_v2,cmd,stat_v2,ls_v2,fixed_push_mkdir";
    msg m;
    u8 sig[256];
    if (!cli_send(c, A_CNXN, 0x01000001u, 256 * 1024, host_banner, sizeof(host_banner))) return -1;
    if (!cli_recv(c, &m, 3000) || m.cmd != A_AUTH || m.a0 != 1 || m.len != 20) {
        free(m.data);
        return -1;
    }
    sign(k, k_test_d, m.data, sig);
    free(m.data);
    if (!cli_send(c, A_AUTH, 2, 0, sig, 256)) return -1;
    if (!cli_recv(c, &m, 3000)) return -1;
    if (m.cmd == A_AUTH && m.a0 == 1 && offer) {
        char key[800];
        mg_adb_rsa_format(k, key);
        strcat(key, " tester@megler-tests");
        free(m.data);
        if (!cli_send(c, A_AUTH, 3, 0, key, (u32)strlen(key) + 1)) return -1;
        if (!cli_recv(c, &m, wait_ms)) return 0;
    }
    if (m.cmd != A_CNXN) {
        free(m.data);
        return 0;
    }
    c->max = m.a1;
    snprintf(c->banner, sizeof(c->banner), "%s", (const char *)m.data);
    free(m.data);
    return 1;
}

/* A stream opened and everything the daemon writes to it gathered (each write answered OKAY) until it closes it. */
typedef struct got {
    char *data;
    size_t n;
    bool closed;
} got;

static bool cli_open(cli *c, u32 local, const char *service, u32 *remote)
{
    msg m;
    if (!cli_send(c, A_OPEN, local, 0, service, (u32)strlen(service) + 1)) return false;
    if (!cli_recv(c, &m, 5000)) return false;
    free(m.data);
    *remote = m.a0;
    return m.cmd == A_OKAY && m.a1 == local && m.a0 != 0;
}

/* Gathers the stream's writes until it closes, or `stop_after` bytes, or ms pass with nothing. */
static void cli_gather(cli *c, u32 local, u32 remote, got *g, size_t stop_after, int ms)
{
    msg m;
    while (!g->closed && (!stop_after || g->n < stop_after) && cli_recv(c, &m, ms)) {
        if (m.cmd == A_WRTE && m.a1 == local) {
            g->data = (char *)mg_realloc(g->data, g->n + m.len + 1);
            memcpy(g->data + g->n, m.data, m.len);
            g->n += m.len;
            g->data[g->n] = 0;
            cli_send(c, A_OKAY, local, remote, NULL, 0);
        } else if (m.cmd == A_CLSE && m.a1 == local) {
            g->closed = true;
        }
        free(m.data);
    }
}

/* Writes to the stream in pieces of the payload limit, each after the daemon's OKAY for the one before. */
static bool cli_write(cli *c, u32 local, u32 remote, const void *buf, size_t n, got *g)
{
    const u8 *p = (const u8 *)buf;
    while (n) {
        u32 k = n > c->max ? c->max : (u32)n;
        msg m;
        bool okayed = false;
        if (!cli_send(c, A_WRTE, local, remote, p, k)) return false;
        while (!okayed) {
            if (!cli_recv(c, &m, 5000)) return false;
            if (m.cmd == A_OKAY && m.a1 == local) okayed = true;
            else if (m.cmd == A_WRTE && m.a1 == local && g) {
                g->data = (char *)mg_realloc(g->data, g->n + m.len + 1);
                memcpy(g->data + g->n, m.data, m.len);
                g->n += m.len;
                g->data[g->n] = 0;
                cli_send(c, A_OKAY, local, remote, NULL, 0);
            } else if (m.cmd == A_CLSE) {
                free(m.data);
                return false;
            }
            free(m.data);
        }
        p += k;
        n -= k;
    }
    return true;
}

/* shell_v2's packets apart: stdout, stderr, the exit status (-1: none). */
static void v2_parts(const got *g, char *out, size_t out_cap, char *err, size_t err_cap, int *status)
{
    size_t at = 0, no = 0, ne = 0;
    *status = -1;
    while (at + 5 <= g->n) {
        u8 id = (u8)g->data[at];
        u32 len = get32((const u8 *)g->data + at + 1);
        const char *p = g->data + at + 5;
        if (at + 5 + len > g->n) break;
        if (id == 1 && no + len < out_cap) {
            memcpy(out + no, p, len);
            no += len;
        } else if (id == 2 && ne + len < err_cap) {
            memcpy(err + ne, p, len);
            ne += len;
        } else if (id == 3 && len == 1) {
            *status = (u8)p[0];
        }
        at += 5 + len;
    }
    out[no] = 0;
    err[ne] = 0;
}

static int run_v2(cli *c, u32 local, const char *command, char *out, size_t out_cap, char *err, size_t err_cap)
{
    char service[600];
    u32 remote = 0;
    got g;
    int status = -2;
    memset(&g, 0, sizeof(g));
    snprintf(service, sizeof(service), "shell,v2,raw:%s", command);
    if (!cli_open(c, local, service, &remote)) {
        out[0] = err[0] = 0;
        return -3;
    }
    cli_gather(c, local, remote, &g, 0, 5000);
    v2_parts(&g, out, out_cap, err, err_cap, &status);
    free(g.data);
    return status;
}

/* ------------------------------------------------------------------------------------------------------ the parts */

static void test_crypto(const mg_adb_rsa_key *k)
{
    static const u8 abc_md5[16] = { 0x90, 0x01, 0x50, 0x98, 0x3c, 0xd2, 0x4f, 0xb0, 0xd6, 0x96, 0x3f, 0x7d, 0x28, 0xe1, 0x7f, 0x72 };
    u8 md[16], raw[16], token[20], sig[256];
    char b64[32], key[800], fp[48];
    mg_adb_rsa_key back;
    int i;
    mg_adb_md5("abc", 3, md);
    CHECK(!memcmp(md, abc_md5, 16));
    mg_adb_md5("", 0, md);
    CHECK(md[0] == 0xd4 && md[1] == 0x1d && md[15] == 0x7e);
    CHECK(mg_adb_base64_encode((const u8 *)"Megler", 6, b64) == 8 && !strcmp(b64, "TWVnbGVy"));
    CHECK(mg_adb_base64_encode((const u8 *)"adb", 3, b64) == 4 && !strcmp(b64, "YWRi"));
    CHECK(mg_adb_base64_encode((const u8 *)"ad", 2, b64) == 4 && !strcmp(b64, "YWQ="));
    CHECK(mg_adb_base64_decode("YWQ=", 4, raw, sizeof(raw)) == 2 && raw[0] == 'a' && raw[1] == 'd');
    CHECK(mg_adb_base64_decode("Y!Q=", 4, raw, sizeof(raw)) < 0);
    /* The key through adb's format and back; its n0inv: n[0] * n0inv == -1 mod 2^32. */
    CHECK((u32)(k->n[0] * k->n0inv) == 0xffffffffu);
    mg_adb_rsa_format(k, key);
    CHECK(strlen(key) == 700);
    CHECK(mg_adb_rsa_parse(key, strlen(key), &back) && !memcmp(back.n, k->n, sizeof(k->n)) && !memcmp(back.rr, k->rr, sizeof(k->rr)) && back.e == 65537);
    CHECK(mg_adb_key_fingerprint(key, strlen(key), fp) && strlen(fp) == 47 && fp[2] == ':');
    CHECK(!mg_adb_rsa_parse("TWVnbGVy", 8, &back));
    /* A signature made with the private exponent is the key's; a token one bit off, or a signature one bit off, are not. */
    for (i = 0; i < 20; i++) token[i] = (u8)(i * 7 + 1);
    sign(k, k_test_d, token, sig);
    CHECK(mg_adb_rsa_verify(k, token, 20, sig, 256));
    token[3] ^= 1;
    CHECK(!mg_adb_rsa_verify(k, token, 20, sig, 256));
    token[3] ^= 1;
    sig[100] ^= 0x10;
    CHECK(!mg_adb_rsa_verify(k, token, 20, sig, 256));
}

static volatile i32 g_asked, g_answer;
static char g_asked_comment[128];

static int ask(void *user, const char *fingerprint, const char *comment)
{
    (void)user;
    (void)fingerprint;
    mg_atomic_add(&g_asked, 1);
    snprintf(g_asked_comment, sizeof(g_asked_comment), "%s", comment);
    return g_answer;
}

static void test_auth(int port, const mg_adb_rsa_key *k)
{
    cli c;
    msg m;
    u32 remote;
    /* A key the user refuses: no CNXN, and an OPEN is not answered. */
    g_answer = MG_ADBD_KEY_REFUSED;
    CHECK(cli_connect(&c, port));
    CHECK(cli_handshake(&c, k, true, 1500) == 0);
    CHECK(g_asked == 1);
    CHECK(!strcmp(g_asked_comment, "tester@megler-tests"));
    cli_send(&c, A_OPEN, 1, 0, "shell:echo no", 14);
    CHECK(!cli_recv(&c, &m, 700) || (m.cmd != A_OKAY && m.cmd != A_WRTE));
    free(m.data);
    cli_close(&c);
    /* The user allows it: CNXN, with the banner's features. */
    g_answer = MG_ADBD_KEY_ALLOWED;
    CHECK(cli_connect(&c, port));
    CHECK(cli_handshake(&c, k, true, 3000) == 1);
    CHECK(g_asked == 2);
    CHECK(!strncmp(c.banner, "device::", 8) && strstr(c.banner, "features=shell_v2"));
    CHECK(c.max == 256 * 1024);
    cli_close(&c);
    /* Kept: the next connection's signature is taken at once, nobody asked. */
    CHECK(cli_connect(&c, port));
    CHECK(cli_handshake(&c, k, false, 3000) == 1);
    CHECK(g_asked == 2);
    /* An unknown service: closed. */
    CHECK(cli_send(&c, A_OPEN, 9, 0, "nonesuch:", 10));
    CHECK(cli_recv(&c, &m, 3000) && m.cmd == A_CLSE && m.a1 == 9);
    free(m.data);
    (void)remote;
    cli_close(&c);
}

static void test_shell(cli *c)
{
    char out[4096], err[1024];
    int st;
    st = run_v2(c, 11, "echo hello && echo $? ; false || echo 'no more'; ls /nonexistent-adbtest", out, sizeof(out), err, sizeof(err));
    CHECK(!strcmp(out, "hello\n0\nno more\n"));
    CHECK(strstr(err, "No such file or directory") != NULL);
    CHECK(st == 1);
    st = run_v2(c, 12, "nosuchcommand", out, sizeof(out), err, sizeof(err));
    CHECK(st == 127 && strstr(err, "nosuchcommand: inaccessible or not found"));
    mg_sysprop_set("ro.adbtest.prop", "megler-value");
    st = run_v2(c, 13, "getprop ro.adbtest.prop; getprop | grep adbtest", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "megler-value\n[ro.adbtest.prop]: [megler-value]\n"));
    st = run_v2(c, 14, "mkdir -p /data/adbtest/made/deep && echo \"a b\" > /data/adbtest/made/f.txt && cat /data/adbtest/made/f.txt && ls /data/adbtest/made | wc -l", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "a b\n2\n"));
    st = run_v2(c, 15, "cd /data/adbtest/made; pwd; rm -r deep; ls", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "/data/adbtest/made\nf.txt\n"));
    /* Paths against the shell's folder, not the app's. */
    st = run_v2(c, 18, "cd /data/adbtest/made && mkdir rel && touch rel/x && ls rel && rm -r rel", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "x\n"));
    /* $? as the command before it left it, not as the line found it. */
    st = run_v2(c, 20, "false; echo $?; pm install /none.apk > /dev/null; echo \"was $?\"", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "1\nwas 1\n"));
    /* pm install of what is not an APK: refused before anything is handed to the installer. */
    st = run_v2(c, 19, "pm install -r /data/adbtest/made/f.txt", out, sizeof(out), err, sizeof(err));
    CHECK(st == 1 && !strncmp(out, "Failure [INSTALL_FAILED_INVALID_APK", 35));
    /* A folder that only leads to mounts, listed as the app's opendir lists it. */
    st = run_v2(c, 17, "ls /data", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && strstr(out, "adbtest\n"));
    /* `adb logcat`'s own line, export and exec. */
    st = run_v2(c, 16, "export ANDROID_LOG_TAGS=\"''\" ; exec echo  'logcat'", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "logcat\n"));
}

static void test_logcat(cli *c)
{
    char out[16384], err[1024];
    int st;
    mg_log(MG_LOG_INFO, "I/AdbTest: marker 4711 of the tests");
    mg_log(MG_LOG_DEBUG, "D/AdbTest: below the log's level");
    mg_log(MG_LOG_INFO, "adbtest: a line of the core's own");
    st = run_v2(c, 21, "logcat -d -v brief AdbTest:V *:S", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0);
    /* (brief pads the tag to eight, as Android's logcat does: "I/AdbTest ( 4242): ...") */
    CHECK(strstr(out, "I/AdbTest (") && strstr(out, "marker 4711 of the tests"));
    CHECK(strstr(out, "D/AdbTest (") && strstr(out, "below the log's level"));
    CHECK(!strstr(out, "a line of the core's own"));
    st = run_v2(c, 22, "logcat -d -v tag -s adbtest", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && strstr(out, "I/adbtest : a line of the core's own") && !strstr(out, "marker 4711"));
    /* (Filtered: the daemon's own line about this command, tagged adb, has the words too.) */
    st = run_v2(c, 23, "logcat -d -s AdbTest | grep -c 'marker 4711'", out, sizeof(out), err, sizeof(err));
    CHECK(st == 0 && !strcmp(out, "1\n"));
}

static void sync_req(u8 *buf, size_t *n, const char *id, const void *data, u32 len)
{
    memcpy(buf + *n, id, 4);
    put32(buf + *n + 4, len);
    if (len) memcpy(buf + *n + 8, data, len);
    *n += 8 + len;
}

static void test_sync(cli *c)
{
    const char *path = "/data/adbtest/sync/dir/a.bin";
    size_t size = 150000, n = 0, i, at;
    u8 *file = (u8 *)mg_alloc(size), *req = (u8 *)mg_alloc(size + 4096);
    char spec[200];
    u32 remote = 0;
    got g;
    bool names_ok = false;
    for (i = 0; i < size; i++) file[i] = (u8)(i * 131 + (i >> 8));
    memset(&g, 0, sizeof(g));
    CHECK(cli_open(c, 31, "sync:", &remote));
    /* push: SEND "path,mode", DATA of 64 KB at most, DONE with the time */
    snprintf(spec, sizeof(spec), "%s,33188", path);
    sync_req(req, &n, "SEND", spec, (u32)strlen(spec));
    for (at = 0; at < size; at += 65536) sync_req(req, &n, "DATA", file + at, (u32)(size - at > 65536 ? 65536 : size - at));
    sync_req(req, &n, "DONE", NULL, 0);
    put32(req + n - 4, 1700000000u);
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 8, 5000);
    CHECK(g.n == 8 && !memcmp(g.data, "OKAY", 4));
    /* STA2 of it */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "STA2", path, (u32)strlen(path));
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 72, 5000);
    CHECK(g.n == 72 && !memcmp(g.data, "STA2", 4) && get32((u8 *)g.data + 4) == 0);
    CHECK(g.n == 72 && (get32((u8 *)g.data + 24) & 0170000) == 0100000 && get32((u8 *)g.data + 40) == size);
    CHECK(g.n == 72 && get32((u8 *)g.data + 56) == 1700000000u);
    /* STAT of what is not there: zeros */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "STAT", "/data/adbtest/none", 18);
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 16, 5000);
    CHECK(g.n == 16 && !memcmp(g.data, "STAT", 4) && get32((u8 *)g.data + 4) == 0);
    /* LIS2 of its folder: ".", "a.bin", "..", DONE */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "LIS2", "/data/adbtest/sync/dir", 22);
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 0, 1000);
    {
        int count = 0;
        bool done = false;
        at = 0;
        while (at + 76 <= g.n) {
            u32 namelen = get32((u8 *)g.data + at + 72);
            if (!memcmp(g.data + at, "DONE", 4)) {
                done = true;
                break;
            }
            if (namelen == 5 && !memcmp(g.data + at + 76, "a.bin", 5) && get32((u8 *)g.data + at + 40) == size) names_ok = true;
            count++;
            at += 76 + namelen;
        }
        CHECK(done && count == 3 && names_ok);
    }
    /* pull: RECV, DATA pieces, DONE */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "RECV", path, (u32)strlen(path));
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 0, 1000);
    {
        size_t got_bytes = 0;
        bool same = true, done = false;
        at = 0;
        while (at + 8 <= g.n) {
            u32 len = get32((u8 *)g.data + at + 4);
            if (!memcmp(g.data + at, "DONE", 4)) {
                done = true;
                break;
            }
            if (memcmp(g.data + at, "DATA", 4) || at + 8 + len > g.n) break;
            if (got_bytes + len > size || memcmp(g.data + at + 8, file + got_bytes, len)) same = false;
            got_bytes += len;
            at += 8 + len;
        }
        CHECK(done && same && got_bytes == size);
    }
    /* RECV of what is not there: FAIL */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "RECV", "/data/adbtest/none", 18);
    CHECK(cli_write(c, 31, remote, req, n, &g));
    cli_gather(c, 31, remote, &g, 8, 3000);
    CHECK(g.n >= 8 && !memcmp(g.data, "FAIL", 4));
    /* QUIT: the daemon closes the stream */
    g.n = 0;
    n = 0;
    sync_req(req, &n, "QUIT", NULL, 0);
    cli_write(c, 31, remote, req, n, &g);
    cli_gather(c, 31, remote, &g, 0, 3000);
    CHECK(g.closed);
    free(g.data);
    free(file);
    free(req);
}

static void test_forward(cli *c)
{
    mg_sockaddr a;
    mg_sock *l, *s = NULL;
    int err = 0;
    char service[32], buf[16];
    u32 remote = 0;
    got g;
    u64 until;
    memset(&a, 0, sizeof(a));
    memset(&g, 0, sizeof(g));
    a.family = MG_AF_INET;
    a.addr[0] = 127;
    a.addr[3] = 1;
    l = mg_sock_open(MG_AF_INET, MG_SOCK_STREAM, 6, &err);
    CHECK(l && mg_sock_bind(l, &a, &err) && mg_sock_listen(l, 2, &err) && mg_sock_name(l, false, &a, &err));
    if (!l) return;
    snprintf(service, sizeof(service), "tcp:%u", a.port);
    CHECK(cli_open(c, 41, service, &remote));
    until = mg_time_monotonic_ns() + 3000000000ull;
    while (!s && mg_time_monotonic_ns() < until) {
        s = mg_sock_accept(l, NULL, &err);
        if (!s) mg_sleep_ns(1000000);
    }
    CHECK(s != NULL);
    if (s) {
        i32 r = -1;
        CHECK(cli_write(c, 41, remote, "ping", 4, &g));
        until = mg_time_monotonic_ns() + 3000000000ull;
        while (mg_time_monotonic_ns() < until && (r = mg_sock_recv(s, buf, sizeof(buf), 0, NULL, NULL, &err)) < 0) mg_sleep_ns(1000000);
        CHECK(r == 4 && !memcmp(buf, "ping", 4));
        mg_sock_send(s, "pong", 4, 0, NULL, &err);
        cli_gather(c, 41, remote, &g, 4, 3000);
        CHECK(g.n == 4 && !memcmp(g.data, "pong", 4));
        mg_sock_close(s);
        cli_gather(c, 41, remote, &g, 0, 3000);
        CHECK(g.closed);
    }
    mg_sock_close(l);
    free(g.data);
}

/* Whether the daemon holds a port within ms milliseconds (want: it does), or holds none (want false). */
static bool port_within(bool want, int ms)
{
    for (; ms > 0; ms -= 20) {
        if ((mg_adbd_port() > 0) == want) return true;
        mg_sleep_ns(20000000);
    }
    return (mg_adbd_port() > 0) == want;
}

/* Whether the connection ends within ms milliseconds (anything it says meanwhile read past). */
static bool ends_within(cli *c, int ms)
{
    msg m;
    u64 until = mg_time_monotonic_ns() + (u64)ms * 1000000ull;
    while (mg_time_monotonic_ns() < until) {
        bool got = cli_recv(c, &m, 200);
        free(m.data);
        if (!got && m.cmd == 0) {
            int err = 0;
            u8 b;
            i32 r = mg_sock_recv(c->s, &b, 1, 0, NULL, NULL, &err);
            if (r == 0 || (r < 0 && err != MG_NE_AGAIN)) return true;
        }
    }
    return false;
}

/*
 * USB debugging's switch, Settings.Global's adb_enabled in the shared switches' file: nothing listens while it is not 1; on,
 * the port is held; off again, the port goes and the connection is ended. And "Revoke USB debugging authorizations": the
 * keys forgotten, the connection ended, the computer unauthorized when it comes back.
 */
static void test_switch(const char *scratch, const mg_adb_rsa_key *k)
{
    char *file = mg_sprintf("%s/adbd/global-settings.ini", scratch), *keys = mg_sprintf("%s/adbd/adb_keys", scratch);
    const char *on = "development_settings_enabled=1\nadb_enabled=1\n", *off = "development_settings_enabled=1\nadb_enabled=0\n";
    mg_adbd_options o;
    mg_stat st;
    cli c;
    mg_path_remove(file, NULL);
    memset(&o, 0, sizeof(o));
    o.port = -1;
    o.loopback_only = true;
    o.keys_path = keys;
    o.ask_key = ask;
    o.enabled_file = file;
    CHECK(mg_adbd_start(&o));
    CHECK(port_within(false, 1200));
    CHECK(mg_file_write_all(file, off, strlen(off)));
    CHECK(port_within(false, 1200));
    CHECK(mg_file_write_all(file, on, strlen(on)));
    CHECK(port_within(true, 2000));
    if (mg_adbd_port() > 0 && cli_connect(&c, mg_adbd_port())) {
        CHECK(cli_handshake(&c, k, false, 3000) == 1);
        mg_file_write_all(file, off, strlen(off));
        mg_adbd_setting_changed();
        CHECK(ends_within(&c, 2000));
        CHECK(port_within(false, 2000));
        cli_close(&c);
    }
    CHECK(mg_file_write_all(file, on, strlen(on)));
    CHECK(port_within(true, 2000));
    if (mg_adbd_port() > 0 && cli_connect(&c, mg_adbd_port())) {
        CHECK(cli_handshake(&c, k, false, 3000) == 1);
        mg_adbd_clear_keys();
        CHECK(ends_within(&c, 2000));
        CHECK(!mg_path_stat(keys, &st, NULL));
        cli_close(&c);
        /* Back again: its key unknown, the user asked; allowed this once, nothing kept. */
        g_answer = MG_ADBD_KEY_ALLOWED_ONCE;
        if (cli_connect(&c, mg_adbd_port())) {
            CHECK(cli_handshake(&c, k, true, 3000) == 1);
            CHECK(!mg_path_stat(keys, &st, NULL));
            cli_close(&c);
        }
    }
    mg_adbd_stop();
    free(file);
    free(keys);
}

int mg_adbd_tests_run(const char *scratch, mg_test_sink sink, void *user, int *checks)
{
    int was_checks = t_checks, was_failed = t_failed, failed, port = 0, i;
    mg_adb_rsa_key key;
    mg_adbd_options o;
    char *keys = mg_sprintf("%s/adbd/adb_keys", scratch), *dir = mg_sprintf("%s/adbd/data", scratch);
    cli c;
    t_sink = sink;
    t_sink_user = user;
    t_checks = t_failed = 0;
    mg_adb_rsa_from_modulus(k_test_n, 65537, &key);
    test_crypto(&key);
    mg_path_remove(keys, NULL);
    mg_path_mkdirs(dir);
    /* The guest's /data/adbtest is a folder of the scratch's. */
    mg_fs_mount("/data/adbtest", dir);
    memset(&o, 0, sizeof(o));
    o.port = -1;
    o.loopback_only = true;
    o.keys_path = keys;
    o.ask_key = ask;
    o.package = "megler.adbtest";
    g_asked = 0;
    CHECK(mg_adbd_start(&o));
    for (i = 0; i < 500 && !(port = mg_adbd_port()); i++) mg_sleep_ns(10000000);
    CHECK(port > 0);
    /* A phone may refuse an app its own loopback (mg_net_tests.c): there it is said, and the rest left out. */
    if (port > 0 && !strcmp(mg_host_name(), "win32-arm") && !cli_connect(&c, port)) {
        say("adbd: THIS PHONE REFUSES AN APP ITS OWN LOOPBACK: the daemon's tests through it are left out");
        port = 0;
    } else if (port > 0 && !strcmp(mg_host_name(), "win32-arm")) {
        cli_close(&c);
    }
    if (port > 0) {
        test_auth(port, &key);
        CHECK(cli_connect(&c, port) && cli_handshake(&c, &key, false, 3000) == 1);
        if (c.s) {
            test_shell(&c);
            test_logcat(&c);
            test_sync(&c);
            test_forward(&c);
            cli_close(&c);
        }
    }
    mg_adbd_stop();
    CHECK(mg_adbd_port() == 0);
    if (port > 0) test_switch(scratch, &key);
    free(keys);
    free(dir);
    failed = t_failed;
    say("adbd: %d checks, %d failed", t_checks, failed);
    if (checks) *checks += t_checks;
    t_checks = was_checks + t_checks;
    t_failed = was_failed + failed;
    return failed;
}

/* ------------------------------------------------------------------------------------------------------ mg_tests --adbd */

static bool g_allow_all;

static int serve_ask(void *user, const char *fingerprint, const char *comment)
{
    (void)user;
    printf("adbd: a key not allowed yet, %s (%s): %s\n", fingerprint, comment, g_allow_all ? "allowed" : "refused");
    fflush(stdout);
    return g_allow_all ? MG_ADBD_KEY_ALLOWED : MG_ADBD_KEY_REFUSED;
}

int mg_adbd_serve(const char *data_dir, int port, bool allow)
{
    megler_config config;
    mg_adbd_options o;
    char *app = mg_sprintf("%s/app", data_dir), *sdcard = mg_sprintf("%s/sdcard", data_dir), *own = mg_sprintf("%s/apps/megler.adbd/sdcard", data_dir);
    char *stop = mg_sprintf("%s/stop", data_dir), *keys = mg_sprintf("%s/adb_keys", data_dir);
    u64 until = mg_time_monotonic_ns() + 600000000000ull;
    mg_stat st;
    memset(&config, 0, sizeof(config));
    config.data_dir = data_dir;
    config.package_dir = data_dir;
    /* (No log of the config's: the host's own print has every line already.) */
    megler_init(&config);
    mg_fs_configure("megler.adbd", app, own);
    mg_fs_shared_storage(sdcard, NULL, 0);
    mg_sysprop_set("ro.product.model", "Megler adbd test");
    mg_sysprop_set("ro.product.name", "megler_adbd");
    mg_sysprop_set("ro.product.device", "megler");
    mg_sysprop_set("ro.build.version.release", "9");
    mg_sysprop_set("ro.build.version.sdk", "28");
    mg_path_remove(stop, NULL);
    g_allow_all = allow;
    memset(&o, 0, sizeof(o));
    o.port = port;
    o.keys_path = keys;
    o.ask_key = serve_ask;
    o.package = "megler.adbd";
    if (!mg_adbd_start(&o)) return 1;
    printf("adbd: serving %s; the file %s ends it\n", data_dir, stop);
    fflush(stdout);
    while (mg_time_monotonic_ns() < until && !mg_path_stat(stop, &st, NULL)) mg_sleep_ns(200000000ull);
    mg_adbd_stop();
    mg_path_remove(stop, NULL);
    free(app);
    free(sdcard);
    free(own);
    free(stop);
    free(keys);
    return 0;
}
