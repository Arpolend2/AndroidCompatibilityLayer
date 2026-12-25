// SHA-1 (FIPS 180-4) for dex2oat's build ID: tools/android9-art/include/openssl/sha.h says why it is here.
#include <openssl/sha.h>
#include <string.h>

static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

static void sha1_block(SHA_CTX *c, const uint8_t *p)
{
    uint32_t w[80], a, b, d, e, f, k, t, cc;
    int i;
    for (i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3]; e = c->h[4];
    for (i = 0; i < 80; i++) {
        if (i < 20) { f = (b & cc) | (~b & d); k = 0x5a827999; }
        else if (i < 40) { f = b ^ cc ^ d; k = 0x6ed9eba1; }
        else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); k = 0x8f1bbcdc; }
        else { f = b ^ cc ^ d; k = 0xca62c1d6; }
        t = rol(a, 5) + f + e + k + w[i];
        e = d; d = cc; cc = rol(b, 30); b = a; a = t;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e;
}

extern "C" int SHA1_Init(SHA_CTX *c)
{
    static const uint32_t h0[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    memcpy(c->h, h0, sizeof(h0));
    c->length = 0;
    c->used = 0;
    return 1;
}

extern "C" int SHA1_Update(SHA_CTX *c, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    c->length += len;
    while (len) {
        size_t n = 64 - c->used < len ? 64 - c->used : len;
        memcpy(c->block + c->used, p, n);
        c->used += n; p += n; len -= n;
        if (c->used == 64) { sha1_block(c, c->block); c->used = 0; }
    }
    return 1;
}

extern "C" int SHA1_Final(uint8_t out[SHA_DIGEST_LENGTH], SHA_CTX *c)
{
    uint64_t bits = c->length * 8;
    uint8_t pad = 0x80, len[8];
    int i;
    SHA1_Update(c, &pad, 1);
    pad = 0;
    while (c->used != 56) SHA1_Update(c, &pad, 1);
    for (i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
    SHA1_Update(c, len, 8);
    for (i = 0; i < 20; i++) out[i] = (uint8_t)(c->h[i / 4] >> (24 - 8 * (i % 4)));
    return 1;
}
