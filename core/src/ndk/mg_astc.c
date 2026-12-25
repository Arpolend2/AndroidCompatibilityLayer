/*
 * ASTC's LDR profile, decoded: what an Android phone's graphics processor reads, for one that has none.
 *
 * Adaptive Scalable Texture Compression (the Khronos Data Format Specification, "ASTC") is the texture format of
 * Android's OpenGL ES 3.2 and of GL_KHR_texture_compression_astc_ldr, which every graphics processor of a phone of the
 * last ten years has: Adreno from the 400s, Mali from the T600s, PowerVR Rogue. Direct3D has none, and neither has ANGLE
 * over it, so a game made for ASTC alone -- World of Tanks Blitz since 11.20, whose downloadable content is published as
 * ASTC packs and nothing else -- found no pack for this phone and stopped (mg_gltex.c says what then becomes of a texture).
 *
 * A block is 128 bits for a footprint of 4x4 to 12x12 pixels. Here each block is decoded to RGBA8 as the specification
 * says, bit for bit where it says how: the block mode (the weight grid, its range, one plane or two), void-extent blocks
 * of one colour, one to four partitions chosen by the specification's hash, the colour endpoint modes of the LDR profile
 * (luminance, luminance and alpha, RGB and RGBA, direct, base and offset, base and scale, with blue contraction),
 * integer sequences of bits, trits and quints, the unquantization of colours and weights, the weight grid's bilinear
 * infill, and the interpolation in 16 bits; the 8 bits kept are the top ones, as GL_EXT_texture_compression_astc_decode_mode
 * describes for RGBA8 decoding. What the LDR profile does not allow -- an HDR endpoint mode, an HDR void extent, a
 * reserved block mode, a grid larger than the block, more than 18 colour values -- is the error colour, magenta, as the
 * specification has it for a decoder of that profile. 3D blocks are not decoded (no 2D texture has them).
 */
#include "mg_egl.h"

#include <string.h>

/* The ranges of an integer sequence, by index: how many trits, quints and bits a value takes. */
enum { Q2, Q3, Q4, Q5, Q6, Q8, Q10, Q12, Q16, Q20, Q24, Q32, Q40, Q48, Q64, Q80, Q96, Q128, Q160, Q192, Q256, Q_COUNT };
static const u8 k_ise[Q_COUNT][3] = {
    { 0, 0, 1 }, { 1, 0, 0 }, { 0, 0, 2 }, { 0, 1, 0 }, { 1, 0, 1 }, { 0, 0, 3 }, { 0, 1, 1 }, { 1, 0, 2 }, { 0, 0, 4 }, { 0, 1, 2 },
    { 1, 0, 3 }, { 0, 0, 5 }, { 0, 1, 3 }, { 1, 0, 4 }, { 0, 0, 6 }, { 0, 1, 4 }, { 1, 0, 5 }, { 0, 0, 7 }, { 0, 1, 5 }, { 1, 0, 6 },
    { 0, 0, 8 },
};

/* The bits `count` values of a range take. */
static u32 ise_bits(u32 count, u32 q)
{
    u32 b = k_ise[q][2] * count;
    if (k_ise[q][0]) b += (8 * count + 4) / 5;
    else if (k_ise[q][1]) b += (7 * count + 2) / 3;
    return b;
}

/* ------------------------------------------------------------------------ bits */

/* A block's 128 bits as two little-endian words; bits read from a position, at most 32 at a time, nothing past 128. */
typedef struct bits128 {
    u64 w[2];
} bits128;

static u32 bits_at(const bits128 *b, u32 pos, u32 n)
{
    u64 v;
    if (!n || pos >= 128) return 0;
    if (pos < 64) {
        v = b->w[0] >> pos;
        if (pos && pos + n > 64) v |= b->w[1] << (64 - pos);
    } else {
        v = b->w[1] >> (pos - 64);
    }
    return (u32)(n >= 32 ? v : v & ((1ull << n) - 1));
}

static u64 reverse64(u64 v)
{
    v = (v >> 1 & 0x5555555555555555ull) | (v & 0x5555555555555555ull) << 1;
    v = (v >> 2 & 0x3333333333333333ull) | (v & 0x3333333333333333ull) << 2;
    v = (v >> 4 & 0x0F0F0F0F0F0F0F0Full) | (v & 0x0F0F0F0F0F0F0F0Full) << 4;
    v = (v >> 8 & 0x00FF00FF00FF00FFull) | (v & 0x00FF00FF00FF00FFull) << 8;
    v = (v >> 16 & 0x0000FFFF0000FFFFull) | (v & 0x0000FFFF0000FFFFull) << 16;
    return v >> 32 | v << 32;
}

/* A sequence being read: where, and where it ends (bits past its end read as zero, as a sequence's last group has them). */
typedef struct reader {
    const bits128 *b;
    u32 pos, end;
} reader;

static u32 take(reader *r, u32 n)
{
    u32 v = 0, avail = r->pos < r->end ? r->end - r->pos : 0;
    if (n && avail) v = bits_at(r->b, r->pos, n < avail ? n : avail);
    r->pos += n;
    return v;
}

/* Five trits from the eight bits of a group, as the specification unpacks them. */
static void trits_of(u32 t, u32 out[5])
{
    u32 c;
    if ((t >> 2 & 7) == 7) {
        c = (t >> 5 & 7) << 2 | (t & 3);
        out[4] = out[3] = 2;
    } else {
        c = t & 0x1F;
        if ((t >> 5 & 3) == 3) {
            out[4] = 2;
            out[3] = t >> 7 & 1;
        } else {
            out[4] = t >> 7 & 1;
            out[3] = t >> 5 & 3;
        }
    }
    if ((c & 3) == 3) {
        out[2] = 2;
        out[1] = c >> 4 & 1;
        out[0] = (c >> 3 & 1) << 1 | ((c >> 2 & 1) & ~(c >> 3) & 1);
    } else if ((c >> 2 & 3) == 3) {
        out[2] = 2;
        out[1] = 2;
        out[0] = c & 3;
    } else {
        out[2] = c >> 4 & 1;
        out[1] = c >> 2 & 3;
        out[0] = (c >> 1 & 1) << 1 | ((c & 1) & ~(c >> 1) & 1);
    }
}

/* Three quints from the seven bits of a group. */
static void quints_of(u32 q, u32 out[3])
{
    u32 c;
    if ((q >> 1 & 3) == 3 && (q >> 5 & 3) == 0) {
        out[2] = (q & 1) << 2 | ((q >> 4 & 1) & ~q & 1) << 1 | ((q >> 3 & 1) & ~q & 1);
        out[1] = out[0] = 4;
        return;
    }
    if ((q >> 1 & 3) == 3) {
        out[2] = 4;
        c = (q >> 3 & 3) << 3 | (~(q >> 5) & 3) << 1 | (q & 1);
    } else {
        out[2] = q >> 5 & 3;
        c = q & 0x1F;
    }
    if ((c & 7) == 5) {
        out[1] = 4;
        out[0] = c >> 3 & 3;
    } else {
        out[1] = c >> 3 & 3;
        out[0] = c & 7;
    }
}

/* `count` values of range `q` from `r`, each its trit or quint above its bits. */
static void ise_decode(reader *r, u32 count, u32 q, u8 *out)
{
    u32 bits = k_ise[q][2], i, k;
    if (k_ise[q][0]) {
        for (i = 0; i < count; i += 5) {
            u32 m[5], t, tr[5];
            m[0] = take(r, bits);
            t = take(r, 2);
            m[1] = take(r, bits);
            t |= take(r, 2) << 2;
            m[2] = take(r, bits);
            t |= take(r, 1) << 4;
            m[3] = take(r, bits);
            t |= take(r, 2) << 5;
            m[4] = take(r, bits);
            t |= take(r, 1) << 7;
            trits_of(t, tr);
            for (k = 0; k < 5 && i + k < count; k++) out[i + k] = (u8)(tr[k] << bits | m[k]);
        }
    } else if (k_ise[q][1]) {
        for (i = 0; i < count; i += 3) {
            u32 m[3], v, qu[3];
            m[0] = take(r, bits);
            v = take(r, 3);
            m[1] = take(r, bits);
            v |= take(r, 2) << 3;
            m[2] = take(r, bits);
            v |= take(r, 2) << 5;
            quints_of(v, qu);
            for (k = 0; k < 3 && i + k < count; k++) out[i + k] = (u8)(qu[k] << bits | m[k]);
        }
    } else {
        for (i = 0; i < count; i++) out[i] = (u8)take(r, bits);
    }
}

/* ---------------------------------------------------------- unquantization */

/* A value of `from` bits repeated into `to` bits, its top bits filling the bottom. */
static u32 replicate(u32 v, u32 from, u32 to)
{
    u32 out = 0, have = 0;
    if (!from) return 0;
    v &= (1u << from) - 1;
    while (have < to) {
        out = out << from | v;
        have += from;
    }
    return out >> (have - to);
}

/* A colour endpoint's value of range `q` as 0 to 255. */
static u32 unquant_colour(u32 v, u32 q)
{
    u32 bits = k_ise[q][2], m, d, a, b = 0, c = 0, t;
    u32 bb, cc, dd, ee, ff;
    if (!k_ise[q][0] && !k_ise[q][1]) return replicate(v, bits, 8);
    m = v & ((1u << bits) - 1);
    d = v >> bits;
    a = m & 1 ? 0x1FF : 0;
    bb = m >> 1 & 1;
    cc = m >> 2 & 1;
    dd = m >> 3 & 1;
    ee = m >> 4 & 1;
    ff = m >> 5 & 1;
    if (k_ise[q][0]) {
        switch (bits) {
        case 1: c = 204; break;
        case 2: c = 93; b = bb * 0x116; break;
        case 3: c = 44; b = cc * 0x10A + bb * 0x85; break;
        case 4: c = 22; b = dd * 0x104 + cc * 0x82 + bb * 0x41; break;
        case 5: c = 11; b = ee * 0x102 + dd * 0x81 + cc * 0x40 + bb * 0x20; break;
        case 6: c = 5; b = ff * 0x101 + ee * 0x80 + dd * 0x40 + cc * 0x20 + bb * 0x10; break;
        default: return 0;
        }
    } else {
        switch (bits) {
        case 1: c = 113; break;
        case 2: c = 54; b = bb * 0x10C; break;
        case 3: c = 26; b = cc * 0x105 + bb * 0x82; break;
        case 4: c = 13; b = dd * 0x102 + cc * 0x81 + bb * 0x40; break;
        case 5: c = 6; b = ee * 0x101 + dd * 0x80 + cc * 0x40 + bb * 0x20; break;
        default: return 0;
        }
    }
    t = (d * c + b) ^ a;
    return (a & 0x80) | (t >> 2 & 0x7F);
}

/* A weight's value of range `q` as 0 to 64. */
static u32 unquant_weight(u32 v, u32 q)
{
    u32 bits = k_ise[q][2], m, d, a, b = 0, c = 0, t;
    if (!k_ise[q][0] && !k_ise[q][1]) {
        t = replicate(v, bits, 6);
    } else if (!bits) {
        t = k_ise[q][0] ? v * 32 : v * 16;          /* Q3: 0, 32, 64; Q5: 0, 16, 32, 48, 64 */
        return t > 64 ? 64 : t;
    } else {
        u32 bb, cc;
        m = v & ((1u << bits) - 1);
        d = v >> bits;
        a = m & 1 ? 0x7F : 0;
        bb = m >> 1 & 1;
        cc = m >> 2 & 1;
        if (k_ise[q][0]) {
            switch (bits) {
            case 1: c = 50; break;
            case 2: c = 23; b = bb * 0x45; break;
            case 3: c = 11; b = cc * 0x42 + bb * 0x21; break;
            default: return 0;
            }
        } else {
            switch (bits) {
            case 1: c = 28; break;
            case 2: c = 13; b = bb * 0x42; break;
            default: return 0;
            }
        }
        t = (d * c + b) ^ a;
        t = (a & 0x20) | (t >> 2 & 0x1F);
    }
    return t > 32 ? t + 1 : t;
}

/* ---------------------------------------------------------------- block mode */

typedef struct mode {
    u32 gw, gh;                        /* the weight grid */
    u32 q;                             /* the weights' range */
    bool dual;                         /* two planes of weights */
    u32 weight_bits;
} mode;

/* The eleven bits of a block mode: false for a reserved one, or one this footprint cannot have. */
static bool block_mode(u32 m, u32 bw, u32 bh, mode *out)
{
    u32 r = m >> 4 & 1, h = m >> 9 & 1, d = m >> 10 & 1, a = m >> 5 & 3, b, n;
    if (m & 3) {
        r |= (m & 3) << 1;
        b = m >> 7 & 3;
        switch (m >> 2 & 3) {
        case 0: out->gw = b + 4; out->gh = a + 2; break;
        case 1: out->gw = b + 8; out->gh = a + 2; break;
        case 2: out->gw = a + 2; out->gh = b + 8; break;
        default:
            b &= 1;
            if (m & 0x100) {
                out->gw = b + 2;
                out->gh = a + 2;
            } else {
                out->gw = a + 2;
                out->gh = b + 6;
            }
            break;
        }
    } else {
        r |= (m >> 2 & 3) << 1;
        if (!(m >> 2 & 3)) return false;
        b = m >> 9 & 3;
        switch (m >> 7 & 3) {
        case 0: out->gw = 12; out->gh = a + 2; break;
        case 1: out->gw = a + 2; out->gh = 12; break;
        case 2:
            out->gw = a + 6;
            out->gh = b + 6;
            d = h = 0;
            break;
        default:
            if ((m >> 5 & 3) == 0) {
                out->gw = 6;
                out->gh = 10;
            } else if ((m >> 5 & 3) == 1) {
                out->gw = 10;
                out->gh = 6;
            } else {
                return false;
            }
            break;
        }
    }
    out->q = r - 2 + 6 * h;
    out->dual = d != 0;
    n = out->gw * out->gh * (d ? 2 : 1);
    if (out->gw > bw || out->gh > bh || n > 64) return false;
    out->weight_bits = ise_bits(n, out->q);
    return out->weight_bits >= 24 && out->weight_bits <= 96;
}

/* -------------------------------------------------------------- partitions */

static u32 hash52(u32 p)
{
    p ^= p >> 15;
    p -= p << 17;
    p += p << 7;
    p += p << 4;
    p ^= p >> 5;
    p += p << 16;
    p ^= p >> 7;
    p ^= p >> 3;
    p ^= p << 6;
    p ^= p >> 17;
    return p;
}

/* Which of `count` partitions pixel x, y of a block is in, by the specification's function of the block's seed. */
static u32 partition_of(u32 seed, u32 x, u32 y, u32 count, bool small)
{
    u32 r, s[12], sh1, sh2, sh3, z = 0, i;
    i32 a, b, c, d;
    if (small) {
        x <<= 1;
        y <<= 1;
    }
    seed += (count - 1) * 1024;
    r = hash52(seed);
    s[0] = r & 0xF;
    s[1] = r >> 4 & 0xF;
    s[2] = r >> 8 & 0xF;
    s[3] = r >> 12 & 0xF;
    s[4] = r >> 16 & 0xF;
    s[5] = r >> 20 & 0xF;
    s[6] = r >> 24 & 0xF;
    s[7] = r >> 28 & 0xF;
    s[8] = r >> 18 & 0xF;
    s[9] = r >> 22 & 0xF;
    s[10] = r >> 26 & 0xF;
    s[11] = (r >> 30 | r << 2) & 0xF;
    for (i = 0; i < 12; i++) s[i] *= s[i];
    if (seed & 1) {
        sh1 = seed & 2 ? 4 : 5;
        sh2 = count == 3 ? 6 : 5;
    } else {
        sh1 = count == 3 ? 6 : 5;
        sh2 = seed & 2 ? 4 : 5;
    }
    sh3 = seed & 0x10 ? sh1 : sh2;
    s[0] >>= sh1;
    s[1] >>= sh2;
    s[2] >>= sh1;
    s[3] >>= sh2;
    s[4] >>= sh1;
    s[5] >>= sh2;
    s[6] >>= sh1;
    s[7] >>= sh2;
    s[8] >>= sh3;
    s[9] >>= sh3;
    s[10] >>= sh3;
    s[11] >>= sh3;
    a = (i32)((s[0] * x + s[1] * y + s[10] * z + (r >> 14)) & 0x3F);
    b = (i32)((s[2] * x + s[3] * y + s[11] * z + (r >> 10)) & 0x3F);
    c = (i32)((s[4] * x + s[5] * y + s[8] * z + (r >> 6)) & 0x3F);
    d = (i32)((s[6] * x + s[7] * y + s[9] * z + (r >> 2)) & 0x3F);
    if (count < 4) d = 0;
    if (count < 3) c = 0;
    if (a >= b && a >= c && a >= d) return 0;
    if (b >= c && b >= d) return 1;
    if (c >= d) return 2;
    return 3;
}

/* ---------------------------------------------------------------- endpoints */

static i32 clamp255(i32 v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* The specification's bit_transfer_signed: the top bit of `a` moves to `b`, and `a` becomes a signed 6-bit offset. */
static void bit_transfer(i32 *a, i32 *b)
{
    *b = (*b >> 1) | (*a & 0x80);
    *a = (*a >> 1) & 0x3F;
    if (*a & 0x20) *a -= 0x40;
}

static void set4(i32 *e, i32 r, i32 g, i32 b, i32 a)
{
    e[0] = r;
    e[1] = g;
    e[2] = b;
    e[3] = a;
}

/* Blue contraction: red and green halfway to blue. */
static void contract(i32 *e)
{
    e[0] = (e[0] + e[2]) >> 1;
    e[1] = (e[1] + e[2]) >> 1;
}

/* The two endpoints (RGBA, 0 to 255) of an LDR colour endpoint mode from its values; false for an HDR mode. */
static bool endpoints(u32 cem, const u32 *v, i32 e0[4], i32 e1[4])
{
    i32 x[8], k;
    for (k = 0; k < 8; k++) x[k] = (i32)v[k];
    switch (cem) {
    case 0:
        set4(e0, x[0], x[0], x[0], 255);
        set4(e1, x[1], x[1], x[1], 255);
        return true;
    case 1: {
        i32 l0 = (x[0] >> 2) | (x[1] & 0xC0), l1 = l0 + (x[1] & 0x3F);
        if (l1 > 255) l1 = 255;
        set4(e0, l0, l0, l0, 255);
        set4(e1, l1, l1, l1, 255);
        return true;
    }
    case 4:
        set4(e0, x[0], x[0], x[0], x[2]);
        set4(e1, x[1], x[1], x[1], x[3]);
        return true;
    case 5:
        bit_transfer(&x[1], &x[0]);
        bit_transfer(&x[3], &x[2]);
        set4(e0, x[0], x[0], x[0], x[2]);
        set4(e1, clamp255(x[0] + x[1]), clamp255(x[0] + x[1]), clamp255(x[0] + x[1]), clamp255(x[2] + x[3]));
        return true;
    case 6:
        set4(e0, (x[0] * x[3]) >> 8, (x[1] * x[3]) >> 8, (x[2] * x[3]) >> 8, 255);
        set4(e1, x[0], x[1], x[2], 255);
        return true;
    case 8: case 12: {
        i32 a0 = cem == 12 ? x[6] : 255, a1 = cem == 12 ? x[7] : 255;
        if (x[1] + x[3] + x[5] >= x[0] + x[2] + x[4]) {
            set4(e0, x[0], x[2], x[4], a0);
            set4(e1, x[1], x[3], x[5], a1);
        } else {
            set4(e0, x[1], x[3], x[5], a1);
            set4(e1, x[0], x[2], x[4], a0);
            contract(e0);
            contract(e1);
        }
        return true;
    }
    case 9: case 13: {
        /* (Contracted before they are clamped, as the reference decoder does: a sum past 255 pulls red and green with it.) */
        i32 a0, a1;
        bit_transfer(&x[1], &x[0]);
        bit_transfer(&x[3], &x[2]);
        bit_transfer(&x[5], &x[4]);
        if (cem == 13) {
            bit_transfer(&x[7], &x[6]);
            a0 = x[6];
            a1 = x[6] + x[7];
        } else {
            a0 = a1 = 255;
        }
        if (x[1] + x[3] + x[5] >= 0) {
            set4(e0, x[0], x[2], x[4], a0);
            set4(e1, x[0] + x[1], x[2] + x[3], x[4] + x[5], a1);
        } else {
            set4(e0, x[0] + x[1], x[2] + x[3], x[4] + x[5], a1);
            set4(e1, x[0], x[2], x[4], a0);
            contract(e0);
            contract(e1);
        }
        for (k = 0; k < 4; k++) {
            e0[k] = clamp255(e0[k]);
            e1[k] = clamp255(e1[k]);
        }
        return true;
    }
    case 10:
        set4(e0, (x[0] * x[3]) >> 8, (x[1] * x[3]) >> 8, (x[2] * x[3]) >> 8, x[4]);
        set4(e1, x[0], x[1], x[2], x[5]);
        return true;
    default:
        return false;                  /* 2, 3, 7, 11, 14, 15: HDR */
    }
}

/* --------------------------------------------------------------------- blocks */

static void error_block(u32 n, u8 *rgba)
{
    u32 i;
    for (i = 0; i < n; i++) {
        rgba[i * 4 + 0] = 255;
        rgba[i * 4 + 1] = 0;
        rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = 255;
    }
}

bool mg_astc_block(const u8 block[16], u32 bw, u32 bh, bool srgb, u8 *rgba)
{
    bits128 b, rev;
    mode md;
    reader r;
    u32 n = bw * bh, m, parts, cem[4], config_end, below, extra = 0, ccs = 0, values = 0, q, colour_bits, i, k, x, y, p;
    u8 raw[64], wq[64];
    u32 weights[2][144], v[18], grid[2][64];
    i32 e0[4][4], e1[4][4];
    u8 part[144];
    if (bw < 4 || bh < 4 || bw > 12 || bh > 12) return false;
    memcpy(&b.w[0], block, 8);             /* (every host here is little-endian, as the block's bit order is) */
    memcpy(&b.w[1], block + 8, 8);
    m = bits_at(&b, 0, 11);

    /* A void extent: one colour, four 16-bit values; an HDR one is the error colour here. */
    if ((m & 0x1FF) == 0x1FC) {
        if (m & 0x200) {
            error_block(n, rgba);
            return false;
        }
        for (i = 0; i < n; i++)
            for (k = 0; k < 4; k++) rgba[i * 4 + k] = (u8)(bits_at(&b, 64 + 16 * k, 16) >> 8);
        return true;
    }
    if (!block_mode(m, bw, bh, &md)) {
        error_block(n, rgba);
        return false;
    }
    parts = bits_at(&b, 11, 2) + 1;
    if (parts == 4 && md.dual) {
        error_block(n, rgba);
        return false;
    }
    below = 128 - md.weight_bits;
    if (parts == 1) {
        cem[0] = bits_at(&b, 13, 4);
        config_end = 17;
    } else {
        u32 field = bits_at(&b, 23, 6);
        config_end = 29;
        if (!(field & 3)) {
            for (i = 0; i < parts; i++) cem[i] = field >> 2;
        } else {
            u32 more, base = (field & 3) - 1;
            extra = 3 * parts - 4;
            more = field >> 2 | bits_at(&b, below - extra, extra) << 4;
            for (i = 0; i < parts; i++) cem[i] = (base + (more >> i & 1)) << 2 | (more >> (parts + 2 * i) & 3);
        }
    }
    if (md.dual) {
        ccs = bits_at(&b, below - extra - 2, 2);
        extra += 2;
    }
    for (i = 0; i < parts; i++) values += ((cem[i] >> 2) + 1) * 2;
    if (values > 18 || below - extra < config_end) {
        error_block(n, rgba);
        return false;
    }
    colour_bits = below - extra - config_end;
    for (q = Q256 + 1; q-- > 0;)
        if (ise_bits(values, q) <= colour_bits) break;
    if (q > Q256 || q < Q6) {
        error_block(n, rgba);
        return false;
    }

    /* The colour endpoints, partition by partition. */
    r.b = &b;
    r.pos = config_end;
    r.end = config_end + ise_bits(values, q);
    ise_decode(&r, values, q, raw);
    for (i = 0; i < values; i++) v[i] = unquant_colour(raw[i], q);
    for (i = 0, k = 0; i < parts; i++) {
        u32 vals[8] = { 0 }, j, count = ((cem[i] >> 2) + 1) * 2;
        for (j = 0; j < count; j++) vals[j] = v[k + j];
        k += count;
        if (!endpoints(cem[i], vals, e0[i], e1[i])) {
            error_block(n, rgba);
            return false;
        }
    }

    /* The weights, from the top of the block down, and their grid laid over the pixels. */
    rev.w[0] = reverse64(b.w[1]);
    rev.w[1] = reverse64(b.w[0]);
    r.b = &rev;
    r.pos = 0;
    r.end = md.weight_bits;
    {
        u32 count = md.gw * md.gh * (md.dual ? 2 : 1);
        ise_decode(&r, count, md.q, wq);
        for (i = 0; i < count; i++) {
            u32 w = unquant_weight(wq[i], md.q);
            if (md.dual) grid[i & 1][i >> 1] = w;
            else grid[0][i] = w;
        }
    }
    {
        u32 ds = (1024 + bw / 2) / (bw - 1), dt = (1024 + bh / 2) / (bh - 1), planes = md.dual ? 2 : 1;
        for (y = 0; y < bh; y++)
            for (x = 0; x < bw; x++) {
                u32 gs = (ds * x * (md.gw - 1) + 32) >> 6, gt = (dt * y * (md.gh - 1) + 32) >> 6;
                u32 js = gs >> 4, fs = gs & 15, jt = gt >> 4, ft = gt & 15;
                u32 w11 = (fs * ft + 8) >> 4, w10 = ft - w11, w01 = fs - w11, w00 = 16 - fs - ft + w11;
                u32 js1 = js + 1 < md.gw ? js + 1 : js, jt1 = jt + 1 < md.gh ? jt + 1 : jt;
                for (p = 0; p < planes; p++) {
                    const u32 *g = grid[p];
                    weights[p][y * bw + x] = (g[jt * md.gw + js] * w00 + g[jt * md.gw + js1] * w01 + g[jt1 * md.gw + js] * w10 +
                                              g[jt1 * md.gw + js1] * w11 + 8) >> 4;
                }
            }
    }

    /* Each pixel's partition, and its colour between that partition's endpoints in 16 bits; the top 8 kept. */
    {
        u32 seed = bits_at(&b, 13, 10);
        bool small = n < 31;
        for (y = 0; y < bh; y++)
            for (x = 0; x < bw; x++) part[y * bw + x] = (u8)(parts > 1 ? partition_of(seed, x, y, parts, small) : 0);
    }
    for (i = 0; i < n; i++) {
        const i32 *c0 = e0[part[i]], *c1 = e1[part[i]];
        for (k = 0; k < 4; k++) {
            u32 w = md.dual && k == ccs ? weights[1][i] : weights[0][i];
            u32 l0 = srgb ? (u32)c0[k] << 8 | 0x80 : (u32)c0[k] * 257, l1 = srgb ? (u32)c1[k] << 8 | 0x80 : (u32)c1[k] * 257;
            u32 c = (l0 * (64 - w) + l1 * w + 32) >> 6;
            rgba[i * 4 + k] = (u8)(c >> 8);
        }
    }
    return true;
}

/* For the tests: the unpacking of trits and quints, and the unquantization of a value of a range of `levels` (6 to 256 for a colour, 2 to 32 for a weight). */
void mg_astc_unpack_trits(u32 t, u32 out[5]) { trits_of(t, out); }
void mg_astc_unpack_quints(u32 q, u32 out[3]) { quints_of(q, out); }

u32 mg_astc_unquant(bool weight, u32 levels, u32 v)
{
    static const u16 k_levels[Q_COUNT] = { 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256 };
    u32 q;
    for (q = 0; q < Q_COUNT; q++)
        if (k_levels[q] == levels) return weight ? unquant_weight(v, q) : unquant_colour(v, q);
    return 0xFFFFFFFFu;
}

bool mg_astc_footprint(u32 internal, u32 *bw, u32 *bh)
{
    static const u8 k_fp[14][2] = { { 4, 4 }, { 5, 4 }, { 5, 5 }, { 6, 5 }, { 6, 6 }, { 8, 5 }, { 8, 6 },
                                    { 8, 8 }, { 10, 5 }, { 10, 6 }, { 10, 8 }, { 10, 10 }, { 12, 10 }, { 12, 12 } };
    u32 i;
    if (internal >= 0x93B0 && internal <= 0x93BD) i = internal - 0x93B0;
    else if (internal >= 0x93D0 && internal <= 0x93DD) i = internal - 0x93D0;
    else return false;
    *bw = k_fp[i][0];
    *bh = k_fp[i][1];
    return true;
}

size_t mg_astc_size(u32 internal, u32 w, u32 h)
{
    u32 bw, bh;
    if (!mg_astc_footprint(internal, &bw, &bh)) return 0;
    return (size_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * 16;
}

bool mg_astc_image(u32 internal, const u8 *data, u32 w, u32 h, u8 *rgba, size_t stride)
{
    u32 bw, bh, cols, rows, bx, by, y;
    bool srgb = internal >= 0x93D0, all = true;
    u8 px[144 * 4];
    if (!mg_astc_footprint(internal, &bw, &bh)) return false;
    cols = (w + bw - 1) / bw;
    rows = (h + bh - 1) / bh;
    for (by = 0; by < rows; by++)
        for (bx = 0; bx < cols; bx++) {
            u32 cw = bx * bw + bw <= w ? bw : w - bx * bw, ch = by * bh + bh <= h ? bh : h - by * bh;
            if (!mg_astc_block(data + ((size_t)by * cols + bx) * 16, bw, bh, srgb, px)) all = false;
            for (y = 0; y < ch; y++) memcpy(rgba + (size_t)(by * bh + y) * stride + (size_t)bx * bw * 4, px + (size_t)y * bw * 4, (size_t)cw * 4);
        }
    return all;
}
