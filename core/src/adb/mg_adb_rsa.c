/*
 * adb's keys and signatures, for the daemon's authorization (docs/ADB.md, "Authorization"): RSA 2048 in adb's public key
 * format, the check of a host's signature of the daemon's token, base64, and MD5 for the fingerprint Android shows.
 *
 * Numbers are 64 words of 32 bits, least significant first, and are multiplied in Montgomery's form (R = 2^2048): what
 * the signature check needs is s^e mod n with e = 65537, seventeen products. Written from the algorithms (Montgomery's
 * multiplication, coarsely integrated operand scanning), not from AOSP's mincrypt.
 */
#include "mg_adbd.h"

#include <string.h>

#define W MG_ADB_RSA_WORDS

/* a >= b */
static bool ge(const u32 *a, const u32 *b)
{
    int i;
    for (i = W - 1; i >= 0; i--) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return true;
}

/* a -= b, the borrow out */
static u32 sub(u32 *a, const u32 *b)
{
    u64 borrow = 0;
    int i;
    for (i = 0; i < W; i++) {
        u64 d = (u64)a[i] - b[i] - borrow;
        a[i] = (u32)d;
        borrow = (d >> 32) & 1;
    }
    return (u32)borrow;
}

/* out = a * b / R mod n, with a, b < n. `out` may be a or b. */
static void mont_mul(u32 *out, const u32 *a, const u32 *b, const mg_adb_rsa_key *k)
{
    u32 t[W + 2];
    int i, j;
    memset(t, 0, sizeof(t));
    for (i = 0; i < W; i++) {
        u64 c = 0, x;
        u32 m;
        for (j = 0; j < W; j++) {
            x = (u64)t[j] + (u64)a[j] * b[i] + c;
            t[j] = (u32)x;
            c = x >> 32;
        }
        x = (u64)t[W] + c;
        t[W] = (u32)x;
        t[W + 1] = (u32)(x >> 32);
        m = t[0] * k->n0inv;
        c = ((u64)t[0] + (u64)m * k->n[0]) >> 32;
        for (j = 1; j < W; j++) {
            x = (u64)t[j] + (u64)m * k->n[j] + c;
            t[j - 1] = (u32)x;
            c = x >> 32;
        }
        x = (u64)t[W] + c;
        t[W - 1] = (u32)x;
        t[W] = t[W + 1] + (u32)(x >> 32);
        t[W + 1] = 0;
    }
    if (t[W] || ge(t, k->n)) sub(t, k->n);
    memcpy(out, t, W * sizeof(u32));
}

static void from_be(const u8 *in, u32 *out)
{
    int i;
    for (i = 0; i < W; i++) {
        const u8 *p = in + 4 * (W - 1 - i);
        out[i] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
    }
}

static void to_be(const u32 *in, u8 *out)
{
    int i;
    for (i = 0; i < W; i++) {
        u8 *p = out + 4 * (W - 1 - i);
        p[0] = (u8)(in[i] >> 24);
        p[1] = (u8)(in[i] >> 16);
        p[2] = (u8)(in[i] >> 8);
        p[3] = (u8)in[i];
    }
}

/* n0inv and R^2 mod n from n. */
static void derive(mg_adb_rsa_key *k)
{
    u32 inv = k->n[0], r[W];
    int i, j;
    /* Newton's iteration doubles the bits that are right: 1 (n is odd), then 2, 4, ... 32. */
    for (i = 0; i < 5; i++) inv *= 2 - k->n[0] * inv;
    k->n0inv = (u32)(0u - inv);
    /* R^2 mod n: 1 doubled 4096 times modulo n. */
    memset(r, 0, sizeof(r));
    r[0] = 1;
    for (i = 0; i < 2 * 32 * W; i++) {
        u32 top = r[W - 1] >> 31;
        for (j = W - 1; j > 0; j--) r[j] = r[j] << 1 | r[j - 1] >> 31;
        r[0] <<= 1;
        if (top || ge(r, k->n)) sub(r, k->n);
    }
    memcpy(k->rr, r, sizeof(r));
}

void mg_adb_rsa_from_modulus(const u8 n_be[256], u32 e, mg_adb_rsa_key *out)
{
    memset(out, 0, sizeof(*out));
    from_be(n_be, out->n);
    out->e = e;
    derive(out);
}

/* x^exp mod n for an exponent of `bits` bits given least significant word first. */
static void modexp_words(const mg_adb_rsa_key *k, const u32 *x, const u32 *exp, int bits, u32 *out)
{
    u32 xr[W], acc[W], one[W];
    int i;
    mont_mul(xr, x, k->rr, k);              /* x R */
    memset(one, 0, sizeof(one));
    one[0] = 1;
    mont_mul(acc, one, k->rr, k);           /* R mod n: 1 in Montgomery's form */
    for (i = bits - 1; i >= 0; i--) {
        mont_mul(acc, acc, acc, k);
        if (exp[i / 32] >> (i % 32) & 1) mont_mul(acc, acc, xr, k);
    }
    mont_mul(out, acc, one, k);             /* out of Montgomery's form */
}

void mg_adb_rsa_modexp(const mg_adb_rsa_key *k, const u8 base_be[256], const u8 exp_be[256], u8 out_be[256])
{
    u32 x[W], e[W], r[W];
    from_be(base_be, x);
    from_be(exp_be, e);
    modexp_words(k, x, e, 32 * W, r);
    to_be(r, out_be);
}

bool mg_adb_rsa_verify(const mg_adb_rsa_key *k, const u8 *token, size_t token_len, const u8 *sig, size_t sig_len)
{
    /* DigestInfo of SHA-1, DER: what RSA_sign(NID_sha1) puts before the 20 bytes it is given. */
    static const u8 sha1_info[15] = { 0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00, 0x04, 0x14 };
    u32 s[W], m[W], e[W];
    u8 em[256], want[256];
    size_t pad;
    int bits = 0;
    if (sig_len != 256 || token_len != 20 || !k->e) return false;
    from_be(sig, s);
    if (ge(s, k->n)) return false;
    memset(e, 0, sizeof(e));
    e[0] = k->e;
    while (bits < 32 && (k->e >> bits)) bits++;
    modexp_words(k, s, e, bits, m);
    to_be(m, em);
    pad = 256 - 3 - sizeof(sha1_info) - 20;
    want[0] = 0;
    want[1] = 1;
    memset(want + 2, 0xff, pad);
    want[2 + pad] = 0;
    memcpy(want + 3 + pad, sha1_info, sizeof(sha1_info));
    memcpy(want + 3 + pad + sizeof(sha1_info), token, 20);
    return !memcmp(em, want, 256);
}

/* ------------------------------------------------------------------------------------------------------- base64 */

static const char k_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

int mg_adb_base64_decode(const char *in, size_t len, u8 *out, size_t cap)
{
    u32 acc = 0;
    int bits = 0;
    size_t i, n = 0;
    bool ended = false;
    for (i = 0; i < len; i++) {
        int v;
        if (in[i] == '=') {
            ended = true;
            continue;
        }
        v = b64_value(in[i]);
        if (v < 0 || ended) return -1;
        acc = acc << 6 | (u32)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= cap) return -1;
            out[n++] = (u8)(acc >> bits);
        }
    }
    return (int)n;
}

size_t mg_adb_base64_encode(const u8 *in, size_t len, char *out)
{
    size_t i, n = 0;
    for (i = 0; i + 2 < len; i += 3) {
        u32 v = (u32)in[i] << 16 | (u32)in[i + 1] << 8 | in[i + 2];
        out[n++] = k_b64[v >> 18];
        out[n++] = k_b64[v >> 12 & 63];
        out[n++] = k_b64[v >> 6 & 63];
        out[n++] = k_b64[v & 63];
    }
    if (i < len) {
        u32 v = (u32)in[i] << 16 | (i + 1 < len ? (u32)in[i + 1] << 8 : 0);
        out[n++] = k_b64[v >> 18];
        out[n++] = k_b64[v >> 12 & 63];
        out[n++] = i + 1 < len ? k_b64[v >> 6 & 63] : '=';
        out[n++] = '=';
    }
    out[n] = 0;
    return n;
}

/* ------------------------------------------------------------------------------------------------------- the key */

#define KEY_BYTES (4 + 4 + 4 * W + 4 * W + 4)

static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static void wr32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

/* The base64 part of a key's text: up to the first space, NUL or end of line. */
static size_t key_part(const char *text, size_t len)
{
    size_t n = 0;
    while (n < len && text[n] && text[n] != ' ' && text[n] != '\t' && text[n] != '\r' && text[n] != '\n') n++;
    return n;
}

bool mg_adb_rsa_parse(const char *text, size_t len, mg_adb_rsa_key *out)
{
    u8 raw[KEY_BYTES + 4];
    int n = mg_adb_base64_decode(text, key_part(text, len), raw, sizeof(raw));
    int i;
    if (n != KEY_BYTES || rd32(raw) != W) return false;
    memset(out, 0, sizeof(*out));
    for (i = 0; i < W; i++) out->n[i] = rd32(raw + 8 + 4 * i);
    out->e = rd32(raw + 8 + 8 * W);
    /* An odd modulus of the full 2048 bits, an odd exponent above 1: what RSA keys are. */
    if (!(out->n[0] & 1) || !(out->n[W - 1] >> 31) || out->e < 3 || !(out->e & 1)) return false;
    derive(out);
    return true;
}

void mg_adb_rsa_format(const mg_adb_rsa_key *k, char *out)
{
    u8 raw[KEY_BYTES];
    int i;
    wr32(raw, W);
    wr32(raw + 4, k->n0inv);
    for (i = 0; i < W; i++) {
        wr32(raw + 8 + 4 * i, k->n[i]);
        wr32(raw + 8 + 4 * W + 4 * i, k->rr[i]);
    }
    wr32(raw + 8 + 8 * W, k->e);
    mg_adb_base64_encode(raw, sizeof(raw), out);
}

bool mg_adb_key_fingerprint(const char *text, size_t len, char *out)
{
    u8 raw[KEY_BYTES + 4], md[16];
    int n = mg_adb_base64_decode(text, key_part(text, len), raw, sizeof(raw)), i;
    if (n <= 0) return false;
    mg_adb_md5(raw, (size_t)n, md);
    for (i = 0; i < 16; i++) {
        static const char hex[] = "0123456789ABCDEF";
        out[3 * i] = hex[md[i] >> 4];
        out[3 * i + 1] = hex[md[i] & 15];
        out[3 * i + 2] = i < 15 ? ':' : 0;
    }
    return true;
}

/* ------------------------------------------------------------------------------------------------------- MD5 (RFC 1321) */

static u32 rol(u32 x, int c) { return x << c | x >> (32 - c); }

static void md5_block(u32 h[4], const u8 *p)
{
    static const u32 K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af,
        0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
        0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
        0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97,
        0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
    static const u8 S[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                              5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21,
                              6, 10, 15, 21, 6, 10, 15, 21 };
    u32 m[16], a = h[0], b = h[1], c = h[2], d = h[3];
    int i;
    for (i = 0; i < 16; i++) m[i] = rd32(p + 4 * i);
    for (i = 0; i < 64; i++) {
        u32 f, t;
        int g;
        if (i < 16) {
            f = (b & c) | (~b & d);
            g = i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);
            g = (5 * i + 1) & 15;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = (3 * i + 5) & 15;
        } else {
            f = c ^ (b | ~d);
            g = (7 * i) & 15;
        }
        t = d;
        d = c;
        c = b;
        b = b + rol(a + f + K[i] + m[g], S[i]);
        a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
}

void mg_adb_md5(const void *data, size_t len, u8 out[16])
{
    u32 h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    const u8 *p = (const u8 *)data;
    u8 tail[128];
    size_t left = len, n;
    u64 bits = (u64)len * 8;
    int i;
    while (left >= 64) {
        md5_block(h, p);
        p += 64;
        left -= 64;
    }
    memset(tail, 0, sizeof(tail));
    memcpy(tail, p, left);
    tail[left] = 0x80;
    n = left + 1 + 8 <= 64 ? 64 : 128;
    for (i = 0; i < 8; i++) tail[n - 8 + i] = (u8)(bits >> (8 * i));
    md5_block(h, tail);
    if (n == 128) md5_block(h, tail + 64);
    for (i = 0; i < 4; i++) wr32(out + 4 * i, h[i]);
}
