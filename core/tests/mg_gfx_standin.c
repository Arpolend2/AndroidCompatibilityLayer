/*
 * A stand-in for the shell's drawing, for tests (mg_gfx_standin.h).
 *
 * It draws straight into the memory it is given, so flush and touched have
 * nothing to do. Shape edges are not smoothed: a pixel is drawn when its
 * centre is inside the shape (on a left or top edge: inside),
 * and every number is worked out the same way on every machine, so a test
 * can name the pixels it expects.
 *
 * What it does as the contract says: filled and stroked rectangles, round
 * rectangles, ovals and paths under any matrix, both fill rules; the blend
 * modes but one; clips by rectangle; save and restore; bitmaps stretched,
 * with the paint's alpha, its blend and its colour filter; PNG files read
 * and written.
 *
 * What it does in its own way, each of which a test of real drawing would
 * have to know:
 *
 *   - Curves are polygons: each Bezier is 24 straight pieces.
 *   - A stroke is a rectangle along each straight piece, lengthened by half
 *     the width at every corner. That is exact for lines and for shapes with
 *     right angles; other corners are neither mitered, rounded nor bevelled,
 *     and round caps are square.
 *   - A clip is a rectangle of whole pixels: the box of what was asked for
 *     when the matrix rotates, and for a path the pixels inside its fill
 *     rule. A rectangle cut out of the clip is kept (eight of them at most)
 *     when the matrix does not rotate; paths cut out of the clip use the
 *     same per-pixel mask as intersected paths.
 *   - A layer is a picture of its own, the size of its box (its bounds
 *     within the clip), transparent to begin with: what follows is drawn into
 *     it, and at the restore it is put onto what is under it by its alpha and
 *     its blend mode, as far as the clip and the cut-outs outside it let it --
 *     an animation's mattes and masks (Lottie's: DST_IN, DST_OUT layers within
 *     a layer) need that. Without memory for it, it is a save whose alpha
 *     multiplies what is drawn until the restore. A blurred layer
 *     (save_layer_blur) is drawn into memory of its own too, blurred at the restore by a
 *     Gaussian of the standard deviation megler.h gives (to three of them,
 *     in two passes) and laid over the picture by its alpha.
 *   - OVERLAY is drawn as SRC_OVER. Shadows are not drawn.
 *   - Bitmap filtering interpolates premultiplied channels and clamps to
 *     the source rectangle; transformed rectangle edges remain hard.
 *   - A gradient is its first colour, a bitmap shader its bitmap's top left
 *     pixel.
 *   - Text is boxes. Every UTF-16 unit advances (0.6 + letter_spacing) *
 *     text_size * text_scale_x, and every unit above U+0020 other than
 *     U+00A0 is a filled box 0.5 * text_size * text_scale_x wide and 0.7 *
 *     text_size high standing on the baseline, at the start of its advance.
 *     The ascent is 0.8 and the descent 0.2 of the text size, top and bottom
 *     the same, no leading. All typefaces are that one; skew, fake bold and
 *     the paint's style do nothing to it. A line breaks after spaces. A
 *     glyph's outline (text_path) is its box, four lines clockwise.
 *   - Image files: PNG only, not interlaced (every colour type and bit
 *     depth, tRNS included; the chunks' checksums are not looked at). An
 *     image asked for at another size than its own is sampled at the nearest
 *     pixel. Everything is written as PNG, JPEG too.
 */
#include <math.h>
#include <stdio.h>
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
#include <arm_neon.h>
#define STANDIN_NEON 1
#endif

#include "zlib.h"

#include "../src/mg_base.h"
#include "../src/host/mg_host.h"
#include "mg_gfx_standin.h"

/* (A hint to the cache to read ahead: GCC's and clang's; MSVC has none of that name, and goes without.) */
#if defined(__GNUC__) || defined(__clang__)
#define standin_prefetch(p) __builtin_prefetch(p)
#else
#define standin_prefetch(p) ((void)(p))
#endif

#if defined(__QNXNTO__) && defined(__GNUC__) && !defined(__clang__)
/*
 * BlackBerry 10's GCC 4.8 makes mg_rd32's and mg_wr32's memcpy a store to the stack and a load back, at every pixel read
 * or written here (a 576x1024 video picture scaled to 720x1280: 10 ms a frame on the Leap, 4 so). Pixels are words: a type
 * that may alias anything is one ldr or str. The stand-in's own, not the core's.
 */
typedef u32 __attribute__((aligned(1), may_alias)) standin_word;
static inline u32 standin_rd32(const void *p) { return *(const standin_word *)p; }
static inline void standin_wr32(void *p, u32 v) { *(standin_word *)p = v; }
#define mg_rd32 standin_rd32
#define mg_wr32 standin_wr32
#endif

#define MAX_CUTS 8
#define CURVE_PIECES 24

typedef struct sclip {
    size_t refs;
    struct sclip *parent;
    i32 box[4];
    bool difference;
    u8 *pixels;                        /* path coverage, packed to box */
} sclip;

typedef struct sstate {
    float m[6];
    i32 clip[4];                       /* left, top, right, bottom, in pixels, inside the bitmap */
    i32 cut[MAX_CUTS][4];              /* rectangles taken out of it */
    i32 cuts;
    u32 alpha;                         /* the layers' alphas multiplied, 0..255 */
    sclip *path_clip;                  /* shared by saved states until a later path clip changes it */
    u8 *under;                         /* a blurred layer's: the pixels it is laid over at its restore (NULL: none) */
    double sigma;                      /* ... its blur's standard deviation in pixels, */
    bool clamp;                        /* ... whether its edge is carried on beyond it, */
    u32 layer_alpha;                   /* ... and its own alpha */
    u8 *own;                           /* a layer's own pixels as allocated (NULL: none) */
    int layer_blend;                   /* how it is put on (not blurred) */
    bool blurred;
} sstate;

typedef struct scanvas {
    u8 *px;
    i32 w, h, stride;
    sstate *st;                        /* st[depth] is the current one */
    i32 depth, cap;
    u8 *mask;                          /* w * h: which pixels the shape being drawn covers; all zero between calls */
    i32 box[4];                        /* the part of the mask that may be set */
    /*
     * A fill of the whole canvas not written yet (pend_out writes it): every pixel is pend_c. An app's window begins every
     * frame so -- a clear, then often an opaque rectangle over all of it -- and TikTok Lite's then covers every pixel with
     * its video's opaque picture: two passes over 720x1280 for nothing, 4-6 ms a frame on the Leap, whose memory writes a
     * screen in 3. Written at the first drawing that needs the pixels, at flush and canvas_free (the contract's reading
     * points), and where a picture covers some of it; dropped where an opaque picture covers it all, or when the memory is
     * touched.
     */
    bool pend;
    u32 pend_c;
} scanvas;

static void pend_out(scanvas *v);

/* A shader: the stand-in's own is one colour (premultiplied); a shell's own has its colour at each point (mg_gfx_standin.h). */
typedef mg_gfx_standin_shader sshader;

/* The corners of figures, each figure closed or open. */
typedef struct spoints {
    double *xy;
    i32 n, cap;
    i32 *end;                          /* one past each figure's last point */
    bool *closed;
    i32 figures, figure_cap, begun;    /* begun: where the figure being added to starts */
} spoints;

/* ---------------------------------------------------------------- colours */

/* a * b / 255, rounded, without a division (a processor with none, ARMv7-A's, makes each one a call). Exact for 0..255. */
static inline u32 mul255(u32 a, u32 b)
{
    u32 t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

static u32 premultiplied(u32 c)
{
    u32 a = c >> 24;
    if (a == 255) return c;
    return a << 24 | mul255((c >> 16) & 255, a) << 16 | mul255((c >> 8) & 255, a) << 8 | mul255(c & 255, a);
}

static u32 unpremultiplied(u32 p)
{
    u32 a = p >> 24, r, g, b;
    if (!a) return 0;
    if (a == 255) return p;
    r = (((p >> 16) & 255) * 255 + a / 2) / a;
    g = (((p >> 8) & 255) * 255 + a / 2) / a;
    b = ((p & 255) * 255 + a / 2) / a;
    return a << 24 | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}

/* Every channel of a premultiplied pixel by an alpha. */
static u32 faded(u32 p, u32 alpha)
{
    if (alpha >= 255) return p;
    return mul255(p >> 24, alpha) << 24 | mul255((p >> 16) & 255, alpha) << 16 | mul255((p >> 8) & 255, alpha) << 8 | mul255(p & 255, alpha);
}

/* One channel of S on D by megler.h's table, in whole numbers of 255ths. */
static u32 blend_channel(int mode, u32 s, u32 d, u32 sa, u32 da)
{
    u32 v, both = mul255(s, 255 - da) + mul255(d, 255 - sa), x = mul255(s, da), y = mul255(d, sa);
    switch (mode) {
    case MEGLER_GFX_BLEND_CLEAR: v = 0; break;
    case MEGLER_GFX_BLEND_SRC: v = s; break;
    case MEGLER_GFX_BLEND_DST: v = d; break;
    case MEGLER_GFX_BLEND_DST_OVER: v = d + mul255(s, 255 - da); break;
    case MEGLER_GFX_BLEND_SRC_IN: v = x; break;
    case MEGLER_GFX_BLEND_DST_IN: v = y; break;
    case MEGLER_GFX_BLEND_SRC_OUT: v = mul255(s, 255 - da); break;
    case MEGLER_GFX_BLEND_DST_OUT: v = mul255(d, 255 - sa); break;
    case MEGLER_GFX_BLEND_SRC_ATOP: v = x + mul255(d, 255 - sa); break;
    case MEGLER_GFX_BLEND_DST_ATOP: v = y + mul255(s, 255 - da); break;
    case MEGLER_GFX_BLEND_XOR: v = both; break;
    case MEGLER_GFX_BLEND_PLUS: v = s + d; break;
    case MEGLER_GFX_BLEND_MODULATE: v = mul255(s, d); break;
    case MEGLER_GFX_BLEND_SCREEN: v = s + d - mul255(s, d); break;
    case MEGLER_GFX_BLEND_OVERLAY:
        if (2 * d <= da) v = both + 2 * mul255(s, d);
        else {
            u32 overlay = mul255(sa, da), subtract = 2 * mul255(da - d, sa - s);
            v = both + (overlay > subtract ? overlay - subtract : 0);
        }
        break;
    case MEGLER_GFX_BLEND_DARKEN: v = both + (x < y ? x : y); break;
    case MEGLER_GFX_BLEND_LIGHTEN: v = both + (x > y ? x : y); break;
    case MEGLER_GFX_BLEND_MULTIPLY: v = both + mul255(s, d); break;
    default: v = s + mul255(d, 255 - sa); break;
    }
    return v > 255 ? 255 : v;
}

static u32 blended(int mode, u32 s, u32 d)
{
    u32 sa = s >> 24, da = d >> 24;
    if (mode == MEGLER_GFX_BLEND_SRC_OVER) {
        /* (What nearly everything is drawn with: S + D * (1 - Sa), channel by channel, at once.) */
        u32 k = 255 - sa, rb, ag;
        if (sa == 255) return s;
        if (!sa && !(s & 0xffffff)) return d;
        rb = (d & 0x00ff00ffu) * k + 0x00800080u;
        rb = ((rb + ((rb >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
        ag = ((d >> 8) & 0x00ff00ffu) * k + 0x00800080u;
        ag = (ag + ((ag >> 8) & 0x00ff00ffu)) & 0xff00ff00u;
        return s + (rb | ag);
    }
    if (mode == MEGLER_GFX_BLEND_SRC) return s;
    return blend_channel(mode, sa, da, sa, da) << 24 | blend_channel(mode, (s >> 16) & 255, (d >> 16) & 255, sa, da) << 16 |
           blend_channel(mode, (s >> 8) & 255, (d >> 8) & 255, sa, da) << 8 | blend_channel(mode, s & 255, d & 255, sa, da);
}

/* --------------------------------------------------------------- canvases */

static sstate *state(scanvas *v) { return &v->st[v->depth]; }

static void clip_retain(sclip *clip)
{
    if (clip) clip->refs++;
}

static void clip_release(sclip *clip)
{
    while (clip && --clip->refs == 0) {
        sclip *parent = clip->parent;
        free(clip->pixels);
        free(clip);
        clip = parent;
    }
}

static bool path_clip_contains(const sstate *s, i32 x, i32 y)
{
    const sclip *clip;
    for (clip = s->path_clip; clip; clip = clip->parent) {
        i32 width = clip->box[2] - clip->box[0];
        bool inside = x >= clip->box[0] && x < clip->box[2] && y >= clip->box[1] && y < clip->box[3] &&
                      clip->pixels[(size_t)(y - clip->box[1]) * (size_t)width + (size_t)(x - clip->box[0])] != 0;
        if (clip->difference ? inside : !inside) return false;
    }
    return true;
}

/* A coordinate as a pixel number that stays a number: far outside any bitmap is as good as infinitely far. */
static i32 pixel_at(double v)
{
    if (!(v == v)) return 0;
    if (v > 1000000000.0) return 1000000000;
    if (v < -1000000000.0) return -1000000000;
    return (i32)v;
}

static void map(const float *m, double x, double y, double *ox, double *oy)
{
    *ox = (double)m[0] * x + (double)m[1] * y + (double)m[2];
    *oy = (double)m[3] * x + (double)m[4] * y + (double)m[5];
}

/* The pixels whose centres are in the box of a rectangle through the matrix. */
static void pixel_box(const float *m, double l, double t, double r, double b, i32 *out)
{
    double x[4], y[4], x0, y0, x1, y1;
    int i;
    map(m, l, t, &x[0], &y[0]);
    map(m, r, t, &x[1], &y[1]);
    map(m, r, b, &x[2], &y[2]);
    map(m, l, b, &x[3], &y[3]);
    x0 = x1 = x[0];
    y0 = y1 = y[0];
    for (i = 1; i < 4; i++) {
        if (x[i] < x0) x0 = x[i];
        if (x[i] > x1) x1 = x[i];
        if (y[i] < y0) y0 = y[i];
        if (y[i] > y1) y1 = y[i];
    }
    out[0] = pixel_at(ceil(x0 - 0.5));
    out[1] = pixel_at(ceil(y0 - 0.5));
    out[2] = pixel_at(ceil(x1 - 0.5));
    out[3] = pixel_at(ceil(y1 - 0.5));
}

static void clip_to(sstate *s, const i32 *box)
{
    if (box[0] > s->clip[0]) s->clip[0] = box[0];
    if (box[1] > s->clip[1]) s->clip[1] = box[1];
    if (box[2] < s->clip[2]) s->clip[2] = box[2];
    if (box[3] < s->clip[3]) s->clip[3] = box[3];
    if (s->clip[2] < s->clip[0]) s->clip[2] = s->clip[0];
    if (s->clip[3] < s->clip[1]) s->clip[3] = s->clip[1];
}

static bool cut_out(const sstate *s, i32 x, i32 y)
{
    i32 i;
    for (i = 0; i < s->cuts; i++)
        if (x >= s->cut[i][0] && x < s->cut[i][2] && y >= s->cut[i][1] && y < s->cut[i][3]) return true;
    return false;
}

static MEGLER_CB void *s_canvas_new(void *user, void *pixels, int width, int height, int stride)
{
    scanvas *v;
    (void)user;
    if (!pixels || width <= 0 || height <= 0 || stride < width * 4) return NULL;
    v = (scanvas *)mg_alloc(sizeof(*v));
    memset(v, 0, sizeof(*v));
    v->px = (u8 *)pixels;
    v->w = width;
    v->h = height;
    v->stride = stride;
    v->cap = 8;
    v->st = (sstate *)mg_alloc(sizeof(sstate) * (size_t)v->cap);
    v->st[0].m[0] = v->st[0].m[4] = 1;
    v->st[0].clip[2] = width;
    v->st[0].clip[3] = height;
    v->st[0].alpha = 255;
    return v;
}

static MEGLER_CB void s_canvas_free(void *user, void *canvas)
{
    scanvas *v = (scanvas *)canvas;
    (void)user;
    if (!v) return;
    pend_out(v);
    /* (A blurred layer left open: its own pixels go.) */
    for (i32 d = v->depth; d > 0; d--)
        if (v->st[d].under) {
            free(v->st[d].own);
            v->px = v->st[d].under;
        }
    free(v->mask);
    while (v->depth >= 0) clip_release(v->st[v->depth--].path_clip);
    free(v->st);
    free(v);
}

/* flush: what was drawn is in the memory when this returns (the fill not written yet too). */
static MEGLER_CB void s_flush(void *user, void *canvas)
{
    (void)user;
    if (canvas) pend_out((scanvas *)canvas);
}

/* touched: the memory is the picture now, someone else's writing over any fill not written yet. */
static MEGLER_CB void s_touched(void *user, void *canvas)
{
    (void)user;
    if (canvas) ((scanvas *)canvas)->pend = false;
}

static MEGLER_CB void s_save(void *user, void *canvas)
{
    scanvas *v = (scanvas *)canvas;
    (void)user;
    if (v->depth + 1 >= v->cap) {
        v->cap *= 2;
        v->st = (sstate *)mg_realloc(v->st, sizeof(sstate) * (size_t)v->cap);
    }
    v->st[v->depth + 1] = v->st[v->depth];
    clip_retain(v->st[v->depth + 1].path_clip);
    v->depth++;
    v->st[v->depth].under = NULL;
    v->st[v->depth].own = NULL;
    v->st[v->depth].blurred = false;
}

/*
 * A layer: pixels of its own for its box (the clip, within its bounds), rows of the canvas's stride, addressed as the
 * canvas's are (v->px is as far before them as the box's first row), only the box's columns of them cleared and used.
 * What is drawn from here on is drawn into them, and the layer's alpha is the outer alphas' and its own, put on at its
 * restore (layer_put). An empty box: nothing is drawn, nothing put.
 */
static MEGLER_CB void s_save_layer(void *user, void *canvas, const float *bounds, int alpha, int blend)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    sstate *s;
    i32 box[4], y, h, w;
    u8 *own = NULL;
    s_save(user, canvas);
    s = state(v);
    if (bounds) {
        pixel_box(s->m, bounds[0], bounds[1], bounds[2], bounds[3], box);
        clip_to(s, box);
    }
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;
    h = s->clip[3] - s->clip[1];
    w = s->clip[2] - s->clip[0];
    if (h > 0 && w > 0) own = (u8 *)malloc((size_t)v->stride * (size_t)h);
    if (!own) {
        s->alpha = mul255(s->alpha, (u32)alpha);
        return;
    }
    for (y = 0; y < h; y++) memset(own + (size_t)y * (size_t)v->stride + 4 * (size_t)s->clip[0], 0, 4 * (size_t)w);
    s->own = own;
    s->under = v->px;
    s->layer_alpha = mul255(s->alpha, (u32)alpha);
    s->layer_blend = blend;
    s->alpha = 255;
    v->px = own - (size_t)s->clip[1] * (size_t)v->stride;
}

/* A layer's restore: its pixels put onto those under it, faded by its alpha, by its blend mode, within its box. */
static void layer_put(scanvas *v, sstate *s)
{
    const sstate *outer = &v->st[v->depth - 1];
    i32 x0 = s->clip[0], y0 = s->clip[1], x1 = s->clip[2], y1 = s->clip[3], x, y;
    const u8 *own = v->px;
    const int blend = s->layer_blend;
    v->px = s->under;
    s->under = NULL;
    if (x0 < outer->clip[0]) x0 = outer->clip[0];
    if (y0 < outer->clip[1]) y0 = outer->clip[1];
    if (x1 > outer->clip[2]) x1 = outer->clip[2];
    if (y1 > outer->clip[3]) y1 = outer->clip[3];
    for (y = y0; y < y1; y++) {
        const u8 *from = own + (size_t)y * (size_t)v->stride;
        u8 *row = v->px + (size_t)y * (size_t)v->stride;
        for (x = x0; x < x1; x++) {
            u32 p = faded(mg_rd32(from + 4 * (size_t)x), s->layer_alpha);
            if (blend == MEGLER_GFX_BLEND_SRC_OVER && !p) continue;
            if (outer->cuts && cut_out(outer, x, y)) continue;
            mg_wr32(row + 4 * (size_t)x, blended(blend, p, mg_rd32(row + 4 * (size_t)x)));
        }
    }
    free(s->own);
    s->own = NULL;
}

/*
 * A layer blurred as it is put on: its own pixels, transparent to begin with, the size of the canvas's, in which what follows
 * is drawn until the restore (s_restore, blur_put). Without memory for it, a plain layer.
 */
static MEGLER_CB void s_save_layer_blur(void *user, void *canvas, const float *bounds, int alpha, float radius_x, float radius_y, bool clamp)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    sstate *s;
    u8 *own;
    double det, radius = ((radius_x > 0 ? radius_x : 0) + (radius_y > 0 ? radius_y : 0)) / 2;
    i32 box[4];
    s_save(user, canvas);
    s = state(v);
    if (bounds) {
        pixel_box(s->m, bounds[0], bounds[1], bounds[2], bounds[3], box);
        clip_to(s, box);
    }
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;
    own = (u8 *)calloc((size_t)v->stride, (size_t)v->h);
    if (!own) {
        s->alpha = mul255(s->alpha, (u32)alpha);
        return;
    }
    det = fabs((double)s->m[0] * s->m[4] - (double)s->m[1] * s->m[3]);
    s->sigma = radius > 0 && radius < 1e6 ? (0.57735 * radius + 0.5) * (det > 0 ? sqrt(det) : 1) : 0;
    if (s->sigma > 250) s->sigma = 250;
    s->clamp = clamp;
    s->layer_alpha = (u32)alpha;
    s->under = v->px;
    s->own = own;
    s->blurred = true;
    v->px = own;
}

/* One row or column of premultiplied pixels (n of them, `step` u32s apart) blurred by the kernel k[-reach..reach], into out. */
static void blur_line(const u32 *in, size_t step, i32 n, const double *k, i32 reach, bool clamp, double *out)
{
    i32 i, j, ch, at;
    for (i = 0; i < n; i++) {
        double sum[4] = { 0, 0, 0, 0 };
        for (j = -reach; j <= reach; j++) {
            u32 px;
            at = i + j;
            if (at < 0 || at >= n) {
                if (!clamp) continue;
                at = at < 0 ? 0 : n - 1;
            }
            px = in[(size_t)at * step];
            for (ch = 0; ch < 4; ch++) sum[ch] += k[j] * (double)((px >> (8 * ch)) & 255);
        }
        for (ch = 0; ch < 4; ch++) out[4 * (size_t)i + (size_t)ch] = sum[ch];
    }
}

static u32 blur_pixel(const double *c)
{
    u32 p = 0;
    int ch;
    for (ch = 0; ch < 4; ch++) {
        double x = c[ch] + 0.5;
        p |= (u32)(x >= 255 ? 255 : x <= 0 ? 0 : (i32)x) << (8 * ch);
    }
    return p;
}

/*
 * A blurred layer's restore: its pixels within its box (the clip at its save) blurred, across and then down, what lies beyond
 * the box transparent or, with `clamp`, the box's edge; then laid over the pixels under it by its alpha, as far as the clip
 * outside it lets them be drawn.
 */
static void blur_put(scanvas *v, sstate *s)
{
    const sstate *outer = &v->st[v->depth - 1];
    i32 x0 = s->clip[0], y0 = s->clip[1], x1 = s->clip[2], y1 = s->clip[3], w = x1 - x0, h = y1 - y0, x, y, i, reach;
    u8 *own = v->px;
    v->px = s->under;
    s->under = NULL;
    if (w > 0 && h > 0) {
        u32 *box = (u32 *)mg_alloc(sizeof(u32) * (size_t)w * (size_t)h);
        double *line = (double *)mg_alloc(sizeof(double) * 4 * (size_t)(w > h ? w : h)), *k, total = 0;
        reach = (i32)ceil(3 * s->sigma);
        k = (double *)mg_alloc(sizeof(double) * (size_t)(2 * reach + 1)) + reach;
        for (i = -reach; i <= reach; i++) total += k[i] = s->sigma > 0 ? exp(-(double)i * i / (2 * s->sigma * s->sigma)) : (i == 0);
        for (i = -reach; i <= reach; i++) k[i] /= total;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) box[(size_t)y * (size_t)w + (size_t)x] = mg_rd32(own + (size_t)(y0 + y) * (size_t)v->stride + 4 * (size_t)(x0 + x));
        for (y = 0; y < h; y++) {
            blur_line(box + (size_t)y * (size_t)w, 1, w, k, reach, s->clamp, line);
            for (x = 0; x < w; x++) box[(size_t)y * (size_t)w + (size_t)x] = blur_pixel(line + 4 * (size_t)x);
        }
        for (x = 0; x < w; x++) {
            blur_line(box + x, (size_t)w, h, k, reach, s->clamp, line);
            for (y = 0; y < h; y++) box[(size_t)y * (size_t)w + (size_t)x] = blur_pixel(line + 4 * (size_t)y);
        }
        for (y = y0; y < y1; y++) {
            u8 *row = v->px + (size_t)y * (size_t)v->stride;
            if (y < outer->clip[1] || y >= outer->clip[3]) continue;
            for (x = x0; x < x1; x++) {
                u32 p = faded(box[(size_t)(y - y0) * (size_t)w + (size_t)(x - x0)], s->layer_alpha);
                if (x < outer->clip[0] || x >= outer->clip[2] || !p || (outer->cuts && cut_out(outer, x, y))) continue;
                mg_wr32(row + 4 * (size_t)x, blended(MEGLER_GFX_BLEND_SRC_OVER, p, mg_rd32(row + 4 * (size_t)x)));
            }
        }
        free(k - reach);
        free(line);
        free(box);
    }
    free(own);
    s->own = NULL;
}

static MEGLER_CB void s_restore(void *user, void *canvas)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    float m[6];
    (void)user;
    if (v->depth <= 0) return;
    if (state(v)->under) {
        if (state(v)->blurred) blur_put(v, state(v));
        else layer_put(v, state(v));
    }
    /* The matrix is not the save's to keep (megler.h): the one in force stays. */
    memcpy(m, state(v)->m, sizeof(m));
    clip_release(state(v)->path_clip);
    v->depth--;
    memcpy(state(v)->m, m, sizeof(m));
}

static MEGLER_CB void s_set_matrix(void *user, void *canvas, const float *matrix)
{
    (void)user;
    memcpy(state((scanvas *)canvas)->m, matrix, sizeof(float) * 6);
}

static MEGLER_CB void s_clip_rect(void *user, void *canvas, float left, float top, float right, float bottom, int op)
{
    scanvas *v = (scanvas *)canvas;
    sstate *s = state(v);
    i32 box[4];
    (void)user;
    pixel_box(s->m, left, top, right, bottom, box);
    if (op == MEGLER_GFX_CLIP_INTERSECT) {
        clip_to(s, box);
    } else if (s->m[1] == 0 && s->m[3] == 0 && s->cuts < MAX_CUTS) {
        memcpy(s->cut[s->cuts++], box, sizeof(box));
    }
}

/* ------------------------------------------------------------------ shapes */

static void points_free(spoints *p)
{
    free(p->xy);
    free(p->end);
    free(p->closed);
}

static void points_add(spoints *p, double x, double y)
{
    if (p->n == p->cap) {
        p->cap = p->cap * 2 + 64;
        p->xy = (double *)mg_realloc(p->xy, sizeof(double) * 2 * (size_t)p->cap);
    }
    p->xy[2 * p->n] = x;
    p->xy[2 * p->n + 1] = y;
    p->n++;
}

/* The figure being added to is complete. */
static void points_end(spoints *p, bool closed)
{
    if (p->n == p->begun) return;
    if (p->figures == p->figure_cap) {
        p->figure_cap = p->figure_cap * 2 + 16;
        p->end = (i32 *)mg_realloc(p->end, sizeof(i32) * (size_t)p->figure_cap);
        p->closed = (bool *)mg_realloc(p->closed, sizeof(bool) * (size_t)p->figure_cap);
    }
    p->end[p->figures] = p->n;
    p->closed[p->figures] = closed;
    p->figures++;
    p->begun = p->n;
}

static void points_rect(spoints *p, double l, double t, double r, double b)
{
    points_add(p, l, t);
    points_add(p, r, t);
    points_add(p, r, b);
    points_add(p, l, b);
    points_end(p, true);
}

/* A path as megler.h's draw_path has it, into corners. A stream that is not well formed ends where it goes wrong. */
static void points_path(spoints *p, const float *path, int count)
{
    double cx = 0, cy = 0, t, u, x, y;
    int i = 0, k, verb, need;
    while (path && i < count) {
        if (!(path[i] >= 0 && path[i] <= 4)) break;
        verb = (int)path[i++];
        need = verb == MEGLER_GFX_PATH_QUAD ? 4 : verb == MEGLER_GFX_PATH_CUBIC ? 6 : verb == MEGLER_GFX_PATH_CLOSE ? 0 : 2;
        if (i + need > count) break;
        if (verb == MEGLER_GFX_PATH_CLOSE) {
            points_end(p, true);
            continue;
        }
        if (verb == MEGLER_GFX_PATH_MOVE) {
            points_end(p, false);
            points_add(p, path[i], path[i + 1]);
        } else if (verb == MEGLER_GFX_PATH_LINE) {
            points_add(p, path[i], path[i + 1]);
        } else {
            for (k = 1; k <= CURVE_PIECES; k++) {
                t = (double)k / CURVE_PIECES;
                u = 1 - t;
                if (k == CURVE_PIECES) {
                    x = path[i + need - 2];
                    y = path[i + need - 1];
                } else if (verb == MEGLER_GFX_PATH_QUAD) {
                    x = u * u * cx + 2 * u * t * path[i] + t * t * path[i + 2];
                    y = u * u * cy + 2 * u * t * path[i + 1] + t * t * path[i + 3];
                } else {
                    x = u * u * u * cx + 3 * u * u * t * path[i] + 3 * u * t * t * path[i + 2] + t * t * t * path[i + 4];
                    y = u * u * u * cy + 3 * u * u * t * path[i + 1] + 3 * u * t * t * path[i + 3] + t * t * t * path[i + 5];
                }
                points_add(p, x, y);
            }
        }
        cx = path[i + need - 2];
        cy = path[i + need - 1];
        i += need;
    }
    points_end(p, false);
}

/* A quarter of an ellipse as a cubic: how far along the tangents the control points lie, for a radius of one. */
#define QUARTER 0.5522847f

static int path_cubic(float *o, float x1, float y1, float x2, float y2, float x, float y)
{
    o[0] = MEGLER_GFX_PATH_CUBIC;
    o[1] = x1;
    o[2] = y1;
    o[3] = x2;
    o[4] = y2;
    o[5] = x;
    o[6] = y;
    return 7;
}

static int path_to(float *o, int verb, float x, float y)
{
    o[0] = (float)verb;
    o[1] = x;
    o[2] = y;
    return 3;
}

/* A rectangle with quarter ellipses of radii rx, ry for corners, as a path; rx = half the width and ry = half the height is the oval. */
static int path_round(float *o, float l, float t, float r, float b, float rx, float ry)
{
    float kx = rx * QUARTER, ky = ry * QUARTER;
    int n = 0;
    n += path_to(o + n, MEGLER_GFX_PATH_MOVE, l + rx, t);
    n += path_to(o + n, MEGLER_GFX_PATH_LINE, r - rx, t);
    n += path_cubic(o + n, r - rx + kx, t, r, t + ry - ky, r, t + ry);
    n += path_to(o + n, MEGLER_GFX_PATH_LINE, r, b - ry);
    n += path_cubic(o + n, r, b - ry + ky, r - rx + kx, b, r - rx, b);
    n += path_to(o + n, MEGLER_GFX_PATH_LINE, l + rx, b);
    n += path_cubic(o + n, l + rx - kx, b, l, b - ry + ky, l, b - ry);
    n += path_to(o + n, MEGLER_GFX_PATH_LINE, l, t + ry);
    n += path_cubic(o + n, l, t + ry - ky, l + rx - kx, t, l + rx, t);
    o[n++] = MEGLER_GFX_PATH_CLOSE;
    return n;
}

/*
 * The outline of the figures as figures to fill: a rectangle along every
 * side, half the width to each side of it, and half the width longer at an
 * end where another side follows (so that right angles come out whole) or
 * where the cap is not butt. Every rectangle goes round the same way, so
 * that filling them all by the winding rule is their union.
 */
static void points_stroke(const spoints *in, spoints *out, double half, int cap)
{
    i32 f, s, first = 0;
    for (f = 0; f < in->figures; first = in->end[f], f++) {
        i32 n = in->end[f] - first, sides = in->closed[f] ? n : n - 1;
        if (n < 2) continue;
        for (s = 0; s < sides; s++) {
            const double *a = in->xy + 2 * (size_t)(first + s), *b = in->xy + 2 * (size_t)(first + (s + 1) % n);
            double dx = b[0] - a[0], dy = b[1] - a[1], len = sqrt(dx * dx + dy * dy), ux, uy, nx, ny, before, after;
            if (!(len > 0)) continue;
            ux = dx / len;
            uy = dy / len;
            nx = -uy * half;
            ny = ux * half;
            before = in->closed[f] || s > 0 || cap != MEGLER_GFX_CAP_BUTT ? half : 0;
            after = in->closed[f] || s < sides - 1 || cap != MEGLER_GFX_CAP_BUTT ? half : 0;
            points_add(out, a[0] - ux * before + nx, a[1] - uy * before + ny);
            points_add(out, b[0] + ux * after + nx, b[1] + uy * after + ny);
            points_add(out, b[0] + ux * after - nx, b[1] + uy * after - ny);
            points_add(out, a[0] - ux * before - nx, a[1] - uy * before - ny);
            points_end(out, true);
        }
    }
}

typedef struct sedge {
    double x0, y0, x1, y1;
} sedge;

typedef struct scross {
    double x;
    int way;
} scross;

static bool mask_ready(scanvas *v)
{
    if (!v->mask) {
        v->mask = (u8 *)calloc((size_t)v->w, (size_t)v->h);
        v->box[0] = v->w;
        v->box[1] = v->h;
        v->box[2] = v->box[3] = 0;
    }
    return v->mask != NULL;
}

/* The pixels x0..x1 of row y are covered, as far as the clip lets them be. */
static void mask_span(scanvas *v, i32 y, i32 x0, i32 x1)
{
    const sstate *s = state(v);
    if (x0 < s->clip[0]) x0 = s->clip[0];
    if (x1 > s->clip[2]) x1 = s->clip[2];
    if (x0 >= x1 || y < s->clip[1] || y >= s->clip[3]) return;
    memset(v->mask + (size_t)y * (size_t)v->w + (size_t)x0, 1, (size_t)(x1 - x0));
    if (x0 < v->box[0]) v->box[0] = x0;
    if (x1 > v->box[2]) v->box[2] = x1;
    if (y < v->box[1]) v->box[1] = y;
    if (y + 1 > v->box[3]) v->box[3] = y + 1;
}

/*
 * The figures, every one taken as closed, through the canvas's matrix and
 * onto the mask: row by row, the places where the row through the pixels'
 * centres crosses a side, and the stretches between crossings that are
 * inside by the rule.
 */
static void mask_fill(scanvas *v, const spoints *p, int rule)
{
    const sstate *s = state(v);
    sedge *edges;
    scross *cross;
    double ymin = 0, ymax = 0;
    i32 f, k, first = 0, count = 0, y, y0, y1, i, j, n, winding;
    bool any = false;
    if (!p->n || !mask_ready(v)) return;
    edges = (sedge *)mg_alloc(sizeof(sedge) * (size_t)p->n);
    cross = (scross *)mg_alloc(sizeof(scross) * (size_t)p->n);
    for (f = 0; f < p->figures; first = p->end[f], f++) {
        n = p->end[f] - first;
        for (k = 0; k < n; k++) {
            sedge *e = &edges[count];
            map(s->m, p->xy[2 * (size_t)(first + k)], p->xy[2 * (size_t)(first + k) + 1], &e->x0, &e->y0);
            map(s->m, p->xy[2 * (size_t)(first + (k + 1) % n)], p->xy[2 * (size_t)(first + (k + 1) % n) + 1], &e->x1, &e->y1);
            if (!any || e->y0 < ymin) ymin = e->y0;
            if (!any || e->y0 > ymax) ymax = e->y0;
            any = true;
            /* A side along a row crosses none. */
            if (e->y0 != e->y1 && e->y0 == e->y0 && e->y1 == e->y1) count++;
        }
    }
    y0 = pixel_at(ceil(ymin - 0.5));
    y1 = pixel_at(ceil(ymax - 0.5));
    if (y0 < s->clip[1]) y0 = s->clip[1];
    if (y1 > s->clip[3]) y1 = s->clip[3];
    for (y = y0; y < y1; y++) {
        double at = (double)y + 0.5;
        n = 0;
        for (k = 0; k < count; k++) {
            const sedge *e = &edges[k];
            scross c;
            if ((e->y0 <= at) == (e->y1 <= at)) continue;
            c.x = e->x0 + (at - e->y0) * (e->x1 - e->x0) / (e->y1 - e->y0);
            c.way = e->y1 > e->y0 ? 1 : -1;
            for (j = n; j > 0 && cross[j - 1].x > c.x; j--) cross[j] = cross[j - 1];
            cross[j] = c;
            n++;
        }
        winding = 0;
        for (i = 0; i + 1 < n; i++) {
            winding += cross[i].way;
            if (rule == MEGLER_GFX_EVEN_ODD ? (i & 1) != 0 : winding == 0) continue;
            mask_span(v, y, pixel_at(ceil(cross[i].x - 0.5)), pixel_at(ceil(cross[i + 1].x - 0.5)));
        }
    }
    free(edges);
    free(cross);
}

/* What the mask covers gets the colour (premultiplied), by the blend mode; the mask is clear again afterwards. */
static void mask_paint(scanvas *v, u32 color, int blend)
{
    const sstate *s = state(v);
    i32 x, y;
    if (!v->mask) return;
    for (y = v->box[1]; y < v->box[3]; y++) {
        u8 *m = v->mask + (size_t)y * (size_t)v->w, *row = v->px + (size_t)y * (size_t)v->stride;
        for (x = v->box[0]; x < v->box[2]; x++) {
            if (!m[x]) continue;
            m[x] = 0;
            if ((s->cuts && cut_out(s, x, y)) || !path_clip_contains(s, x, y)) continue;
            mg_wr32(row + 4 * (size_t)x, blended(blend, color, mg_rd32(row + 4 * (size_t)x)));
        }
    }
    v->box[0] = v->w;
    v->box[1] = v->h;
    v->box[2] = v->box[3] = 0;
}

/*
 * Bytes copied, 64 at a time with NEON and the next fetched ahead where the processor has it: the C library's memcpy is
 * QNX's slow one on BlackBerry 10 (a 720x1280 picture in 6 ms on the Leap, this 1).
 */
static void copy_bytes(u8 *d, const u8 *s, size_t n)
{
#if STANDIN_NEON
    for (; n >= 64; n -= 64, s += 64, d += 64) {
        standin_prefetch(s + 512);
        vst1q_u8(d, vld1q_u8(s));
        vst1q_u8(d + 16, vld1q_u8(s + 16));
        vst1q_u8(d + 32, vld1q_u8(s + 32));
        vst1q_u8(d + 48, vld1q_u8(s + 48));
    }
#endif
    if (n) memcpy(d, s, n);
}

/* [x0, x1) x [y0, y1) of the canvas (inside the bitmap) set to a premultiplied colour, a row at a time. */
static void fill_rows(scanvas *v, i32 x0, i32 y0, i32 x1, i32 y1, u32 c)
{
    i32 x, y;
#if STANDIN_NEON
    /* (Sixteen bytes a store: a 720x1280 picture in about 1 ms on the Leap, a word at a time 3 to 4.) */
    const uint32x4_t c4 = vdupq_n_u32(c);
    for (y = y0; y < y1; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride + 4 * (size_t)x0;
        for (x = x0; x + 4 <= x1; x += 4, row += 16) vst1q_u8(row, vreinterpretq_u8_u32(c4));
        for (; x < x1; x++, row += 4) mg_wr32(row, c);
    }
    return;
#endif
    for (y = y0; y < y1; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride + 4 * (size_t)x0;
        if (!((mg_addr)row & 3)) {
            u32 *q = (u32 *)row;
            for (x = x0; x < x1; x++) *q++ = c;
        } else {
            for (x = x0; x < x1; x++, row += 4) mg_wr32(row, c);
        }
    }
}

/* The fill not written yet, written. */
static void pend_out(scanvas *v)
{
    if (!v->pend) return;
    v->pend = false;
    fill_rows(v, 0, 0, v->w, v->h, v->pend_c);
}

/*
 * Whether fills wait at all: a shell's choice (mg_gfx_standin_defer_fills), whose canvases' memory is read only after a
 * flush, as the contract has it; off, every drawing is in the memory when its call returns, which the tests read so.
 */
static volatile bool g_defer_fills;

void mg_gfx_standin_defer_fills(bool on) { g_defer_fills = on; }

/* Whether a fill of the whole canvas can wait: no layer open (each has pixels of its own), no clip but the canvas, nothing cut out. */
static bool pend_can(const scanvas *v, const i32 *box)
{
    i32 i;
    if (!g_defer_fills) return false;
    if (box[0] > 0 || box[1] > 0 || box[2] < v->w || box[3] < v->h) return false;
    for (i = 0; i <= v->depth; i++)
        if (v->st[i].own || v->st[i].under || v->st[i].cuts) return false;
    return true;
}

/*
 * A translucent colour over [x0, x1) of a row by SRC_OVER, to the bit as blended() makes it: four pixels at a time where
 * the processor has NEON (S + D * (255 - Sa) / 255 rounded as mul255 does: (t + 128 + ((t + 128) >> 8)) >> 8 is
 * vrshrn(t + vrshr(t, 8), 8)). A 720x840 one, the shade TikTok lays over its videos, took 18-31 ms on the Leap pixel by
 * pixel and 6-9 ms so.
 */
static void over_row(u8 *row, i32 x0, i32 x1, u32 c)
{
    i32 x = x0;
#if STANDIN_NEON
    if (x1 - x0 >= 4) {
        const uint8x8_t k = vdup_n_u8((uint8_t)(255 - (c >> 24)));
        const uint8x16_t src = vreinterpretq_u8_u32(vdupq_n_u32(c));
        for (; x + 4 <= x1; x += 4) {
            uint8x16_t d;
            standin_prefetch(row + 4 * (size_t)x + 256);
            d = vld1q_u8(row + 4 * (size_t)x);
            uint16x8_t lo = vmull_u8(vget_low_u8(d), k), hi = vmull_u8(vget_high_u8(d), k);
            lo = vaddq_u16(lo, vrshrq_n_u16(lo, 8));
            hi = vaddq_u16(hi, vrshrq_n_u16(hi, 8));
            vst1q_u8(row + 4 * (size_t)x, vaddq_u8(src, vcombine_u8(vrshrn_n_u16(lo, 8), vrshrn_n_u16(hi, 8))));
        }
        /*
         * (The colour, replicated, and the pixels blended stay in the vector registers after this, d16-d31 for long: little
         * else uses them. A thread stopped by a signal has them in its signal frame on its stack (Linux's kernel; QNX's
         * VFP_KEPT_HANDLER), which the collector scans for words that may point into objects -- and a translucent black,
         * 0x4B000000, is an address within the heap of the arm tests under qemu: a bitmap kept for nothing, the natives
         * app's attached-decodes and loose-words steps failing 2 times in 10 after this came. Those registers zeroed here:
         * the caller-saved ones; d8-d15 the function itself gives back as they were.)
         */
#if defined(__aarch64__)
        /* (AArch64: v0-v7 and v16-v31 the caller's to lose; v8-v15's low halves are given back by the function) */
        __asm__ volatile("movi v0.16b, #0\n\tmovi v1.16b, #0\n\tmovi v2.16b, #0\n\tmovi v3.16b, #0\n\t"
                         "movi v4.16b, #0\n\tmovi v5.16b, #0\n\tmovi v6.16b, #0\n\tmovi v7.16b, #0\n\t"
                         "movi v16.16b, #0\n\tmovi v17.16b, #0\n\tmovi v18.16b, #0\n\tmovi v19.16b, #0\n\t"
                         "movi v20.16b, #0\n\tmovi v21.16b, #0\n\tmovi v22.16b, #0\n\tmovi v23.16b, #0\n\t"
                         "movi v24.16b, #0\n\tmovi v25.16b, #0\n\tmovi v26.16b, #0\n\tmovi v27.16b, #0\n\t"
                         "movi v28.16b, #0\n\tmovi v29.16b, #0\n\tmovi v30.16b, #0\n\tmovi v31.16b, #0"
                         ::: "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
                           "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
#elif defined(__arm__)
        __asm__ volatile("vmov.i32 q0, #0\n\tvmov.i32 q1, #0\n\tvmov.i32 q2, #0\n\tvmov.i32 q3, #0\n\t"
                         "vmov.i32 q8, #0\n\tvmov.i32 q9, #0\n\tvmov.i32 q10, #0\n\tvmov.i32 q11, #0\n\t"
                         "vmov.i32 q12, #0\n\tvmov.i32 q13, #0\n\tvmov.i32 q14, #0\n\tvmov.i32 q15, #0"
                         ::: "q0", "q1", "q2", "q3", "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15");
#endif
    }
#endif
    for (; x < x1; x++) mg_wr32(row + 4 * (size_t)x, blended(MEGLER_GFX_BLEND_SRC_OVER, c, mg_rd32(row + 4 * (size_t)x)));
}

/* The same, by a blend mode, the cut-out rectangles left alone. */
static void blend_rows(scanvas *v, const sstate *s, i32 x0, i32 y0, i32 x1, i32 y1, u32 c, int blend)
{
    i32 x, y;
    if (blend == MEGLER_GFX_BLEND_DST || (blend == MEGLER_GFX_BLEND_SRC_OVER && !c)) return;
    if (!s->cuts && !s->path_clip && (blend == MEGLER_GFX_BLEND_CLEAR || blend == MEGLER_GFX_BLEND_SRC || (blend == MEGLER_GFX_BLEND_SRC_OVER && (c >> 24) == 255))) {
        fill_rows(v, x0, y0, x1, y1, blend == MEGLER_GFX_BLEND_CLEAR ? 0 : c);
        return;
    }
    if (!s->cuts && !s->path_clip && blend == MEGLER_GFX_BLEND_SRC_OVER) {
        for (y = y0; y < y1; y++) over_row(v->px + (size_t)y * (size_t)v->stride, x0, x1, c);
        return;
    }
    for (y = y0; y < y1; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride;
        for (x = x0; x < x1; x++) {
            if ((s->cuts && cut_out(s, x, y)) || !path_clip_contains(s, x, y)) continue;
            mg_wr32(row + 4 * (size_t)x, blended(blend, c, mg_rd32(row + 4 * (size_t)x)));
        }
    }
}

/* The colour a call draws with: the paint's, or the shader's with the paint's alpha and filter, and the layers' alpha over all of it. */
static u32 source_of(scanvas *v, const megler_gfx_paint *p, const sshader *shader)
{
    u32 c = premultiplied(p->color);
    if (shader) c = faded(shader->color, p->color >> 24);
    if (p->filter_mode >= 0) c = blended(p->filter_mode, premultiplied(p->filter_color), c);
    return faded(c, state(v)->alpha);
}

/*
 * A shell's own shader (mg_gfx_standin.h): its colour at a pixel's centre, mapped back through the canvas's matrix to the
 * drawing's coordinates, with the paint's alpha and filter and the layers' alpha over it, as source_of gives one colour.
 */
static u32 shade_of(scanvas *v, const megler_gfx_paint *p, const sshader *sh, double px, double py)
{
    const float *m = state(v)->m;
    double det = (double)m[0] * m[4] - (double)m[1] * m[3], dx = px - m[2], dy = py - m[5], x, y;
    u32 c;
    if (!(fabs(det) > 1e-30)) return 0;
    x = (m[4] * dx - m[1] * dy) / det;
    y = (m[0] * dy - m[3] * dx) / det;
    c = faded(sh->at(sh, x, y), p->color >> 24);
    if (p->filter_mode >= 0) c = blended(p->filter_mode, premultiplied(p->filter_color), c);
    return faded(c, state(v)->alpha);
}

/* Whether a call paints with a shell's own shader, pixel by pixel. */
static bool shaded(const void *shader) { return shader && ((const sshader *)shader)->at; }

/*
 * The colours of n pixels of a row, from pixel (x0, y), as shade_of gives each: the drawing's point of the first pixel's
 * centre and the step to the next through the canvas's matrix once, the shader asked for the whole row where it can (span),
 * then the paint's alpha and filter and the layers' alpha. A full-screen gradient not the same along x -- TikTok Lite's
 * at every change of video -- took 0.34 s (linear) to 0.68 s (radial) on the Leap pixel by pixel.
 */
static void shade_span(scanvas *v, const megler_gfx_paint *p, const sshader *sh, i32 x0, i32 y, i32 n, u32 *out)
{
    const float *m = state(v)->m;
    double det = (double)m[0] * m[4] - (double)m[1] * m[3], dx, dy, x, y0, sx, sy;
    u32 alpha = p->color >> 24, layer = state(v)->alpha;
    i32 i;
    if (!(fabs(det) > 1e-30)) {
        memset(out, 0, (size_t)n * 4);
        return;
    }
    dx = x0 + 0.5 - m[2];
    dy = y + 0.5 - m[5];
    x = (m[4] * dx - m[1] * dy) / det;
    y0 = (m[0] * dy - m[3] * dx) / det;
    sx = m[4] / det;
    sy = -m[3] / det;
    if (sh->span) sh->span(sh, x, y0, sx, sy, n, out);
    else
        for (i = 0; i < n; i++) out[i] = sh->at(sh, x + i * sx, y0 + i * sy);
    if (alpha >= 255 && p->filter_mode < 0 && layer >= 255) return;
    for (i = 0; i < n; i++) {
        u32 c = faded(out[i], alpha);
        if (p->filter_mode >= 0) c = blended(p->filter_mode, premultiplied(p->filter_color), c);
        out[i] = faded(c, layer);
    }
}

/* Pixels of their own colours over [x0, x0 + n) of a row by SRC_OVER, to the bit as blended() makes them: four at a time with NEON. */
static void over_span(u8 *row, i32 x0, i32 n, const u32 *src)
{
    i32 i = 0;
    u8 *d = row + 4 * (size_t)x0;
#if STANDIN_NEON
    for (; i + 4 <= n; i += 4) {
        uint32x4_t s;
        uint8x16_t k;
        /* (Four transparent pixels -- a gradient's clear end -- leave the row as it is, not read or written.) */
        if (!(src[i] | src[i + 1] | src[i + 2] | src[i + 3])) continue;
        s = vld1q_u32(src + i);
        k = vreinterpretq_u8_u32(vmulq_n_u32(vsubq_u32(vdupq_n_u32(255), vshrq_n_u32(s, 24)), 0x01010101u));
        uint8x16_t dd = vld1q_u8(d + 4 * (size_t)i);
        uint16x8_t lo = vmull_u8(vget_low_u8(dd), vget_low_u8(k)), hi = vmull_u8(vget_high_u8(dd), vget_high_u8(k));
        lo = vaddq_u16(lo, vrshrq_n_u16(lo, 8));
        hi = vaddq_u16(hi, vrshrq_n_u16(hi, 8));
        vst1q_u8(d + 4 * (size_t)i, vaddq_u8(vreinterpretq_u8_u32(s), vcombine_u8(vrshrn_n_u16(lo, 8), vrshrn_n_u16(hi, 8))));
    }
    if (n >= 4) {
        /* (The vector registers zeroed after, as over_row says why.) */
#if defined(__aarch64__)
        __asm__ volatile("movi v0.16b, #0\n\tmovi v1.16b, #0\n\tmovi v2.16b, #0\n\tmovi v3.16b, #0\n\t"
                         "movi v4.16b, #0\n\tmovi v5.16b, #0\n\tmovi v6.16b, #0\n\tmovi v7.16b, #0\n\t"
                         "movi v16.16b, #0\n\tmovi v17.16b, #0\n\tmovi v18.16b, #0\n\tmovi v19.16b, #0\n\t"
                         "movi v20.16b, #0\n\tmovi v21.16b, #0\n\tmovi v22.16b, #0\n\tmovi v23.16b, #0\n\t"
                         "movi v24.16b, #0\n\tmovi v25.16b, #0\n\tmovi v26.16b, #0\n\tmovi v27.16b, #0\n\t"
                         "movi v28.16b, #0\n\tmovi v29.16b, #0\n\tmovi v30.16b, #0\n\tmovi v31.16b, #0"
                         ::: "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23",
                           "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
#elif defined(__arm__)
        __asm__ volatile("vmov.i32 q0, #0\n\tvmov.i32 q1, #0\n\tvmov.i32 q2, #0\n\tvmov.i32 q3, #0\n\t"
                         "vmov.i32 q8, #0\n\tvmov.i32 q9, #0\n\tvmov.i32 q10, #0\n\tvmov.i32 q11, #0\n\t"
                         "vmov.i32 q12, #0\n\tvmov.i32 q13, #0\n\tvmov.i32 q14, #0\n\tvmov.i32 q15, #0"
                         ::: "q0", "q1", "q2", "q3", "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15");
#endif
    }
#endif
    for (; i < n; i++) mg_wr32(d + 4 * (size_t)i, blended(MEGLER_GFX_BLEND_SRC_OVER, src[i], mg_rd32(d + 4 * (size_t)i)));
}

/* [x0, x1) x [y0, y1) painted with such a shader: a row at a time in one colour where it is the same along x, no turn. */
static void shade_rows(scanvas *v, const sstate *s, i32 x0, i32 y0, i32 x1, i32 y1, const megler_gfx_paint *p, const sshader *sh)
{
    i32 x, y;
    const bool rows = sh->same_along_x && s->m[1] == 0 && s->m[3] == 0;
    for (y = y0; y < y1; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride;
        if (rows) {
            blend_rows(v, s, x0, y, x1, y + 1, shade_of(v, p, sh, x0 + 0.5, y + 0.5), p->blend);
            continue;
        }
        {
            /* (A row's colours at once, then laid on: SRC_OVER four at a time where nothing is cut out.) */
            u32 buf[512];
            for (x = x0; x < x1; x += 512) {
                i32 n = x1 - x < 512 ? x1 - x : 512, i;
                shade_span(v, p, sh, x, y, n, buf);
                if (!s->cuts && !s->path_clip && p->blend == MEGLER_GFX_BLEND_SRC_OVER) {
                    over_span(row, x, n, buf);
                    continue;
                }
                for (i = 0; i < n; i++) {
                    if ((s->cuts && cut_out(s, x + i, y)) || !path_clip_contains(s, x + i, y)) continue;
                    mg_wr32(row + 4 * (size_t)(x + i), blended(p->blend, buf[i], mg_rd32(row + 4 * (size_t)(x + i))));
                }
            }
        }
    }
}

/* The mask's pixels painted with such a shader (as mask_paint paints one colour), the mask cleared. */
static void mask_shade(scanvas *v, const megler_gfx_paint *p, const sshader *sh)
{
    const sstate *s = state(v);
    const bool rows = sh->same_along_x && s->m[1] == 0 && s->m[3] == 0;
    i32 x, y;
    if (!v->mask) return;
    for (y = v->box[1]; y < v->box[3]; y++) {
        u8 *m = v->mask + (size_t)y * (size_t)v->w, *row = v->px + (size_t)y * (size_t)v->stride;
        u32 c = rows ? shade_of(v, p, sh, v->box[0] + 0.5, y + 0.5) : 0;
        if (!rows) {
            /* (The row's runs of the mask's pixels: their colours a run at a time, as shade_rows does.) */
            u32 buf[512];
            x = v->box[0];
            while (x < v->box[2]) {
                i32 run, i;
                while (x < v->box[2] && !m[x]) x++;
                for (run = 0; x + run < v->box[2] && m[x + run] && run < 512; run++) m[x + run] = 0;
                if (!run) break;
                shade_span(v, p, sh, x, y, run, buf);
                if (!s->cuts && !s->path_clip && p->blend == MEGLER_GFX_BLEND_SRC_OVER) over_span(row, x, run, buf);
                else
                    for (i = 0; i < run; i++) {
                        if ((s->cuts && cut_out(s, x + i, y)) || !path_clip_contains(s, x + i, y)) continue;
                        mg_wr32(row + 4 * (size_t)(x + i), blended(p->blend, buf[i], mg_rd32(row + 4 * (size_t)(x + i))));
                    }
                x += run;
            }
            continue;
        }
        for (x = v->box[0]; x < v->box[2]; x++) {
            if (!m[x]) continue;
            m[x] = 0;
            if ((s->cuts && cut_out(s, x, y)) || !path_clip_contains(s, x, y)) continue;
            mg_wr32(row + 4 * (size_t)x, blended(p->blend, c, mg_rd32(row + 4 * (size_t)x)));
        }
    }
    v->box[0] = v->w;
    v->box[1] = v->h;
    v->box[2] = v->box[3] = 0;
}

/* How wide a stroke is in the drawing's coordinates: the paint's width, or for a hairline what comes to a pixel. */
static double stroke_half(scanvas *v, const megler_gfx_paint *p)
{
    const float *m = state(v)->m;
    double det = fabs((double)m[0] * m[4] - (double)m[1] * m[3]);
    if (p->stroke_width > 0) return p->stroke_width / 2.0;
    return det > 0 ? 0.5 / sqrt(det) : 0.5;
}

static void draw_points(scanvas *v, spoints *p, int rule, const megler_gfx_paint *paint, void *shader)
{
    spoints outline;
    /* (A shape of a transparent colour laid on by SRC_OVER with no filter changes nothing: TikTok's feed draws a few a frame.) */
    if (!shader && !(paint->color >> 24) && paint->filter_mode < 0 && paint->blend == MEGLER_GFX_BLEND_SRC_OVER) {
        points_free(p);
        return;
    }
    pend_out(v);
    if (paint->style != MEGLER_GFX_STROKE) mask_fill(v, p, rule);
    if (paint->style != MEGLER_GFX_FILL) {
        memset(&outline, 0, sizeof(outline));
        points_stroke(p, &outline, stroke_half(v, paint), paint->cap);
        mask_fill(v, &outline, MEGLER_GFX_WINDING);
        points_free(&outline);
    }
    if (shaded(shader)) mask_shade(v, paint, (const sshader *)shader);
    else mask_paint(v, source_of(v, paint, (const sshader *)shader), paint->blend);
    points_free(p);
}

static MEGLER_CB void s_draw_rect(void *user, void *canvas, float left, float top, float right, float bottom, const megler_gfx_paint *paint, void *shader)
{
    spoints p;
    scanvas *v = (scanvas *)canvas;
    const sstate *st = state(v);
    (void)user;
    /* A filled rectangle under a matrix that keeps it one (no turn): its pixels straight, no mask. */
    if (paint->style == MEGLER_GFX_FILL && st->m[1] == 0 && st->m[3] == 0) {
        i32 box[4];
        pixel_box(st->m, left, top, right, bottom, box);
        if (box[0] < st->clip[0]) box[0] = st->clip[0];
        if (box[1] < st->clip[1]) box[1] = st->clip[1];
        if (box[2] > st->clip[2]) box[2] = st->clip[2];
        if (box[3] > st->clip[3]) box[3] = st->clip[3];
        if (box[0] < box[2] && box[1] < box[3]) {
            u32 c = shaded(shader) ? 0 : source_of(v, paint, (const sshader *)shader);
            /* (One colour over every pixel, replacing them: a fill that can wait, pend.) */
            if (!shaded(shader) && !st->cuts && !st->path_clip && pend_can(v, box) &&
                (paint->blend == MEGLER_GFX_BLEND_SRC || paint->blend == MEGLER_GFX_BLEND_CLEAR || (paint->blend == MEGLER_GFX_BLEND_SRC_OVER && (c >> 24) == 255))) {
                v->pend = true;
                v->pend_c = paint->blend == MEGLER_GFX_BLEND_CLEAR ? 0 : c;
                return;
            }
            pend_out(v);
            if (shaded(shader)) shade_rows(v, st, box[0], box[1], box[2], box[3], paint, (const sshader *)shader);
            else blend_rows(v, st, box[0], box[1], box[2], box[3], c, paint->blend);
        }
        return;
    }
    memset(&p, 0, sizeof(p));
    points_rect(&p, left, top, right, bottom);
    draw_points((scanvas *)canvas, &p, MEGLER_GFX_WINDING, paint, shader);
}

static MEGLER_CB void s_draw_round_rect(void *user, void *canvas, float left, float top, float right, float bottom, float rx, float ry, const megler_gfx_paint *paint,
                              void *shader)
{
    float path[64];
    spoints p;
    (void)user;
    memset(&p, 0, sizeof(p));
    points_path(&p, path, path_round(path, left, top, right, bottom, rx, ry));
    draw_points((scanvas *)canvas, &p, MEGLER_GFX_WINDING, paint, shader);
}

static MEGLER_CB void s_draw_oval(void *user, void *canvas, float left, float top, float right, float bottom, const megler_gfx_paint *paint, void *shader)
{
    s_draw_round_rect(user, canvas, left, top, right, bottom, (right - left) / 2, (bottom - top) / 2, paint, shader);
}

static MEGLER_CB void s_draw_path(void *user, void *canvas, const float *path, int count, int fill, const megler_gfx_paint *paint, void *shader)
{
    spoints p;
    (void)user;
    memset(&p, 0, sizeof(p));
    points_path(&p, path, count);
    draw_points((scanvas *)canvas, &p, fill, paint, shader);
}

/* Keep the path's pixels in device space so later matrix changes do not move the clip. */
static MEGLER_CB void s_clip_path(void *user, void *canvas, const float *path, int count, int fill, int op)
{
    scanvas *v = (scanvas *)canvas;
    sstate *s = state(v);
    spoints p;
    sclip *next, *old;
    double x, y, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    size_t i, mask_size;
    i32 k, box[4], mask_box[4], mask_width, mask_height;
    (void)user;
    if (op != MEGLER_GFX_CLIP_INTERSECT && op != MEGLER_GFX_CLIP_DIFFERENCE) return;
    memset(&p, 0, sizeof(p));
    points_path(&p, path, count);
    if (!p.n) {
        if (op == MEGLER_GFX_CLIP_INTERSECT) {
            box[0] = box[1] = box[2] = box[3] = 0;
            clip_to(s, box);
        }
        points_free(&p);
        return;
    }
    for (k = 0; k < p.n; k++) {
        map(s->m, p.xy[2 * (size_t)k], p.xy[2 * (size_t)k + 1], &x, &y);
        if (!k || x < x0) x0 = x;
        if (!k || x > x1) x1 = x;
        if (!k || y < y0) y0 = y;
        if (!k || y > y1) y1 = y;
    }
    box[0] = pixel_at(ceil(x0 - 0.5));
    box[1] = pixel_at(ceil(y0 - 0.5));
    box[2] = pixel_at(ceil(x1 - 0.5));
    box[3] = pixel_at(ceil(y1 - 0.5));
    if (op == MEGLER_GFX_CLIP_INTERSECT) clip_to(s, box);
    memcpy(mask_box, box, sizeof(mask_box));
    if (mask_box[0] < s->clip[0]) mask_box[0] = s->clip[0];
    if (mask_box[1] < s->clip[1]) mask_box[1] = s->clip[1];
    if (mask_box[2] > s->clip[2]) mask_box[2] = s->clip[2];
    if (mask_box[3] > s->clip[3]) mask_box[3] = s->clip[3];
    if (mask_box[0] < 0) mask_box[0] = 0;
    if (mask_box[1] < 0) mask_box[1] = 0;
    if (mask_box[2] > v->w) mask_box[2] = v->w;
    if (mask_box[3] > v->h) mask_box[3] = v->h;
    mask_width = mask_box[2] - mask_box[0];
    mask_height = mask_box[3] - mask_box[1];
    if (mask_width <= 0 || mask_height <= 0) {
        points_free(&p);
        return;
    }
    mask_fill(v, &p, fill);
    mask_size = (size_t)mask_width * (size_t)mask_height;
    next = (sclip *)mg_alloc(sizeof(*next));
    next->pixels = (u8 *)mg_alloc(mask_size);
    next->box[0] = mask_box[0];
    next->box[1] = mask_box[1];
    next->box[2] = mask_box[2];
    next->box[3] = mask_box[3];
    next->difference = op == MEGLER_GFX_CLIP_DIFFERENCE;
    next->refs = 1;
    old = s->path_clip;
    next->parent = old;
    clip_retain(old);
    for (i = 0; i < (size_t)mask_height; i++) {
        const u8 *source = v->mask ? v->mask + (size_t)(mask_box[1] + (i32)i) * (size_t)v->w + (size_t)mask_box[0] : NULL;
        u8 *destination = next->pixels + i * (size_t)mask_width;
        if (source) memcpy(destination, source, (size_t)mask_width);
        else memset(destination, 0, (size_t)mask_width);
    }
    s->path_clip = next;
    clip_release(old);
    if (v->mask) {
        memset(v->mask, 0, (size_t)v->w * (size_t)v->h);
        v->box[0] = v->w;
        v->box[1] = v->h;
        v->box[2] = v->box[3] = 0;
    }
    points_free(&p);
}

static MEGLER_CB void s_draw_color(void *user, void *canvas, uint32_t color, int blend)
{
    scanvas *v = (scanvas *)canvas;
    const sstate *s = state(v);
    u32 c = faded(premultiplied(color), s->alpha);
    i32 x, y;
    (void)user;
    /* (Nothing to do: drawing nothing over, or the destination kept.) */
    if (blend == MEGLER_GFX_BLEND_DST || (blend == MEGLER_GFX_BLEND_SRC_OVER && !c)) return;
    if (!s->cuts && !s->path_clip && (blend == MEGLER_GFX_BLEND_CLEAR || blend == MEGLER_GFX_BLEND_SRC || (blend == MEGLER_GFX_BLEND_SRC_OVER && (c >> 24) == 255))) {
        if (pend_can(v, s->clip)) {
            v->pend = true;
            v->pend_c = blend == MEGLER_GFX_BLEND_CLEAR ? 0 : c;
            return;
        }
        pend_out(v);
        fill_rows(v, s->clip[0], s->clip[1], s->clip[2], s->clip[3], blend == MEGLER_GFX_BLEND_CLEAR ? 0 : c);
        return;
    }
    pend_out(v);
    for (y = s->clip[1]; y < s->clip[3]; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride;
        for (x = s->clip[0]; x < s->clip[2]; x++) {
            if ((s->cuts && cut_out(s, x, y)) || !path_clip_contains(s, x, y)) continue;
            mg_wr32(row + 4 * (size_t)x, blended(blend, c, mg_rd32(row + 4 * (size_t)x)));
        }
    }
}

static u32 bitmap_sample_linear(const megler_gfx_image *image, double x, double y,
                                i32 left, i32 top, i32 right, i32 bottom)
{
    i32 x0 = pixel_at(floor(x)), y0 = pixel_at(floor(y));
    i32 x1 = x0 + 1, y1 = y0 + 1;
    double fx = x - floor(x), fy = y - floor(y);
    u32 p[4], result = 0;
    int shift;
    if (x0 < left) x0 = left;
    if (x0 > right) x0 = right;
    if (x1 < left) x1 = left;
    if (x1 > right) x1 = right;
    if (y0 < top) y0 = top;
    if (y0 > bottom) y0 = bottom;
    if (y1 < top) y1 = top;
    if (y1 > bottom) y1 = bottom;
    p[0] = mg_rd32((const u8 *)image->pixels + (size_t)y0 * (size_t)image->stride + 4 * (size_t)x0);
    p[1] = mg_rd32((const u8 *)image->pixels + (size_t)y0 * (size_t)image->stride + 4 * (size_t)x1);
    p[2] = mg_rd32((const u8 *)image->pixels + (size_t)y1 * (size_t)image->stride + 4 * (size_t)x0);
    p[3] = mg_rd32((const u8 *)image->pixels + (size_t)y1 * (size_t)image->stride + 4 * (size_t)x1);
    for (shift = 0; shift < 32; shift += 8) {
        double upper = (double)((p[0] >> shift) & 255) * (1 - fx) + (double)((p[1] >> shift) & 255) * fx;
        double lower = (double)((p[2] >> shift) & 255) * (1 - fx) + (double)((p[3] >> shift) & 255) * fx;
        result |= (u32)floor(upper * (1 - fy) + lower * fy + 0.5) << shift;
    }
    return result;
}

/* Sample pixel centres inside dst, clamping the filter to src. */
static MEGLER_CB void s_draw_bitmap(void *user, void *canvas, const megler_gfx_image *image, const float *src, const float *dst, const megler_gfx_paint *paint)
{
    scanvas *v = (scanvas *)canvas;
    const sstate *s = state(v);
    const float *m = s->m;
    double det = (double)m[0] * m[4] - (double)m[1] * m[3], lx, ly, dx, dy;
    i32 box[4], x, y, sx, sy, sx0, sy0, sx1, sy1;
    u32 alpha = paint->color >> 24, filter = premultiplied(paint->filter_color), c;
    megler_gfx_image snapshot;
    void *snapshot_pixels = NULL;
    (void)user;
    if (!image || !image->pixels || !(fabs(det) > 1e-30) || !(dst[2] > dst[0]) || !(dst[3] > dst[1])) return;
    sx0 = pixel_at(floor(src[0]));
    sy0 = pixel_at(floor(src[1]));
    sx1 = pixel_at(ceil(src[2])) - 1;
    sy1 = pixel_at(ceil(src[3])) - 1;
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 > image->width - 1) sx1 = image->width - 1;
    if (sy1 > image->height - 1) sy1 = image->height - 1;
    if (sx1 < sx0 || sy1 < sy0) return;
    if (image->pixels == v->px) {
        size_t bytes = (size_t)image->stride * (size_t)image->height;
        pend_out(v);
        snapshot_pixels = mg_alloc(bytes);
        memcpy(snapshot_pixels, image->pixels, bytes);
        snapshot = *image;
        snapshot.pixels = snapshot_pixels;
        image = &snapshot;
    }
    pixel_box(m, dst[0], dst[1], dst[2], dst[3], box);
    if (box[0] < s->clip[0]) box[0] = s->clip[0];
    if (box[1] < s->clip[1]) box[1] = s->clip[1];
    if (box[2] > s->clip[2]) box[2] = s->clip[2];
    if (box[3] > s->clip[3]) box[3] = s->clip[3];
    /*
     * No turn (what views draw): the source's column of each pixel's column and its row of each row worked out once, by
     * the same sums the general way below does for every pixel (m[1] and m[3] zero, theirs reduce to these), so the
     * picture is the same to the bit; and an opaque pixel of a plain paint written as it is. 12 ms a bitmap on the Leap
     * the general way, Play Store's lists' pictures most of their drawing.
     */
    if (m[1] == 0 && m[3] == 0 && !s->path_clip && !(paint->flags & MEGLER_GFX_FILTER_BITMAP)
        && box[0] < box[2] && box[1] < box[3]) {
        i32 stack_cols[1024], *cols = box[2] - box[0] <= 1024 ? stack_cols : (i32 *)malloc(sizeof(i32) * (size_t)(box[2] - box[0]));
        const bool plain = alpha == 255 && paint->filter_mode < 0 && s->alpha >= 255 && paint->blend == MEGLER_GFX_BLEND_SRC_OVER;
        if (cols) {
            /*
             * (A plain paint with no cut-outs, every column of the box in `dst`: a row whose source pixels were all opaque
             * is the source row's pixels alone, so the next row of the same source row -- a picture made larger, a video's
             * 1024 rows on 1280 -- is a copy of it; and opaque pixels four at a time. 576x1024 on 720x1280: 9-16 ms -> 6-12
             * ms on the Leap, TikTok Lite's videos' every frame.)
             */
            bool every = !s->cuts && plain, row_whole = false, cover;
            i32 last_sy = -1;
            const u8 *last_row = NULL;
            for (x = box[0]; x < box[2]; x++) {
                dx = (double)x + 0.5 - m[2];
                lx = (m[4] * dx - m[1] * 0.0) / det;
                if (!(lx >= dst[0] && lx < dst[2])) {
                    cols[x - box[0]] = -1;
                    every = false;
                    continue;
                }
                sx = pixel_at(floor(src[0] + (lx - dst[0]) * ((double)src[2] - src[0]) / ((double)dst[2] - dst[0])));
                cols[x - box[0]] = sx < sx0 ? sx0 : sx > sx1 ? sx1 : sx;
            }
            /*
             * (A plain picture over all of a canvas whose fill is still to be written (pend): the fill goes only under its
             * pixels that are not opaque, and rows it leaves out -- a video's opaque picture over the black it covers: one
             * pass over the screen and not two.)
             */
            cover = v->pend && every && box[0] == 0 && box[1] == 0 && box[2] == v->w && box[3] == v->h && pend_can(v, box);
            if (!cover) pend_out(v);
            for (y = box[1]; y < box[3]; y++) {
                u8 *row = v->px + (size_t)y * (size_t)v->stride;
                const u8 *from;
                dy = (double)y + 0.5 - m[5];
                ly = (m[0] * dy - m[3] * 0.0) / det;
                if (!(ly >= dst[1] && ly < dst[3])) {
                    if (cover) fill_rows(v, box[0], y, box[2], y + 1, v->pend_c);
                    continue;
                }
                sy = pixel_at(floor(src[1] + (ly - dst[1]) * ((double)src[3] - src[1]) / ((double)dst[3] - dst[1])));
                if (sy < sy0) sy = sy0;
                if (sy > sy1) sy = sy1;
                from = (const u8 *)image->pixels + (size_t)sy * (size_t)image->stride;
                if (every) {
                    if (row_whole && sy == last_sy) {
                        copy_bytes(row + 4 * (size_t)box[0], last_row + 4 * (size_t)box[0], 4 * (size_t)(box[2] - box[0]));
                        last_row = row;
                        continue;
                    }
                    row_whole = true;
                    standin_prefetch(from + 4 * (size_t)cols[0] + (size_t)image->stride);
                    for (x = box[0]; x + 4 <= box[2]; x += 4) {
                        const i32 *cx4 = cols + (x - box[0]);
                        const u32 c0 = mg_rd32(from + 4 * (size_t)cx4[0]), c1 = mg_rd32(from + 4 * (size_t)cx4[1]);
                        standin_prefetch(from + 4 * (size_t)cx4[0] + 256);
                        const u32 c2 = mg_rd32(from + 4 * (size_t)cx4[2]), c3 = mg_rd32(from + 4 * (size_t)cx4[3]);
                        if ((c0 & c1 & c2 & c3) >> 24 == 255) {
                            mg_wr32(row + 4 * (size_t)x, c0);
                            mg_wr32(row + 4 * (size_t)x + 4, c1);
                            mg_wr32(row + 4 * (size_t)x + 8, c2);
                            mg_wr32(row + 4 * (size_t)x + 12, c3);
                            continue;
                        }
                        break;
                    }
                    /* (the rest of the row, or from where a pixel was not opaque, one by one; on the fill there) */
                    if (cover && x < box[2]) fill_rows(v, x, y, box[2], y + 1, v->pend_c);
                    for (; x < box[2]; x++) {
                        c = mg_rd32(from + 4 * (size_t)cols[x - box[0]]);
                        if ((c >> 24) == 255) mg_wr32(row + 4 * (size_t)x, c);
                        else {
                            row_whole = false;
                            if (c) mg_wr32(row + 4 * (size_t)x, blended(MEGLER_GFX_BLEND_SRC_OVER, c, mg_rd32(row + 4 * (size_t)x)));
                        }
                    }
                    last_sy = sy;
                    last_row = row;
                    continue;
                }
                for (x = box[0]; x < box[2]; x++) {
                    const i32 cx = cols[x - box[0]];
                    if (cx < 0 || (s->cuts && cut_out(s, x, y))) continue;
                    c = mg_rd32(from + 4 * (size_t)cx);
                    if (plain) {
                        if ((c >> 24) == 255) mg_wr32(row + 4 * (size_t)x, c);
                        else if (c) mg_wr32(row + 4 * (size_t)x, blended(MEGLER_GFX_BLEND_SRC_OVER, c, mg_rd32(row + 4 * (size_t)x)));
                        continue;
                    }
                    c = faded(c, alpha);
                    if (paint->filter_mode >= 0) c = blended(paint->filter_mode, filter, c);
                    mg_wr32(row + 4 * (size_t)x, blended(paint->blend, faded(c, s->alpha), mg_rd32(row + 4 * (size_t)x)));
                }
            }
            if (cover) v->pend = false;
            if (cols != stack_cols) free(cols);
            free(snapshot_pixels);
            return;
        }
    }
    pend_out(v);
    for (y = box[1]; y < box[3]; y++) {
        u8 *row = v->px + (size_t)y * (size_t)v->stride;
        for (x = box[0]; x < box[2]; x++) {
            dx = (double)x + 0.5 - m[2];
            dy = (double)y + 0.5 - m[5];
            lx = (m[4] * dx - m[1] * dy) / det;
            ly = (m[0] * dy - m[3] * dx) / det;
            if (!(lx >= dst[0] && lx < dst[2] && ly >= dst[1] && ly < dst[3])) continue;
            if ((s->cuts && cut_out(s, x, y)) || !path_clip_contains(s, x, y)) continue;
            dx = src[0] + (lx - dst[0]) * ((double)src[2] - src[0]) / ((double)dst[2] - dst[0]);
            dy = src[1] + (ly - dst[1]) * ((double)src[3] - src[1]) / ((double)dst[3] - dst[1]);
            if (paint->flags & MEGLER_GFX_FILTER_BITMAP) {
                c = bitmap_sample_linear(image, dx - 0.5, dy - 0.5, sx0, sy0, sx1, sy1);
            } else {
                sx = pixel_at(floor(dx));
                sy = pixel_at(floor(dy));
                if (sx < sx0) sx = sx0;
                if (sx > sx1) sx = sx1;
                if (sy < sy0) sy = sy0;
                if (sy > sy1) sy = sy1;
                c = mg_rd32((const u8 *)image->pixels + (size_t)sy * (size_t)image->stride + 4 * (size_t)sx);
            }
            c = faded(c, alpha);
            if (paint->filter_mode >= 0) c = blended(paint->filter_mode, filter, c);
            mg_wr32(row + 4 * (size_t)x, blended(paint->blend, faded(c, s->alpha), mg_rd32(row + 4 * (size_t)x)));
        }
    }
    free(snapshot_pixels);
}

/* ------------------------------------------------------------------- text */

static float advance_of(const megler_gfx_paint *p) { return (0.6f + p->letter_spacing) * p->text_size * p->text_scale_x; }
static float box_width(const megler_gfx_paint *p) { return 0.5f * p->text_size * p->text_scale_x; }
static bool inked(u16 unit) { return unit > 0x20 && unit != 0xA0; }

static MEGLER_CB float s_text_measure(void *user, const uint16_t *text, int count, const megler_gfx_paint *paint, void *typeface)
{
    (void)user;
    (void)text;
    (void)typeface;
    return count > 0 ? (float)count * advance_of(paint) : 0;
}

static MEGLER_CB float s_text_metrics(void *user, const megler_gfx_paint *paint, void *typeface, float *out)
{
    float up = 0.8f * paint->text_size, down = 0.2f * paint->text_size;
    (void)user;
    (void)typeface;
    if (out) {
        out[0] = out[1] = -up;
        out[2] = out[3] = down;
        out[4] = 0;
    }
    return up + down;
}

static MEGLER_CB void s_text_bounds(void *user, const uint16_t *text, int count, const megler_gfx_paint *paint, void *typeface, float *out)
{
    int i, first = -1, last = -1;
    (void)user;
    (void)typeface;
    for (i = 0; i < count; i++)
        if (inked(text[i])) {
            if (first < 0) first = i;
            last = i;
        }
    out[0] = out[1] = out[2] = out[3] = 0;
    if (first < 0) return;
    out[0] = (float)first * advance_of(paint);
    out[1] = -0.7f * paint->text_size;
    out[2] = (float)last * advance_of(paint) + box_width(paint);
}

static bool spacing(u16 unit) { return unit == ' ' || unit == '\t' || unit == '\n'; }

static MEGLER_CB int s_text_break(void *user, const uint16_t *text, int count, float max_width, const megler_gfx_paint *paint, void *typeface, bool words)
{
    float advance = advance_of(paint);
    int line = count, fit = 0, i, kept, best = -1;
    (void)user;
    (void)typeface;
    /* The line is over at a line feed, which belongs to it. */
    for (i = 0; i < count; i++)
        if (text[i] == '\n') {
            line = i + 1;
            break;
        }
    while (fit < line && (float)(fit + 1) * advance <= max_width) fit++;
    if (!words) return fit;
    /* A line may end after spaces or at the end; the spaces it ends with do not count against the width. */
    for (i = 1; i <= line; i++) {
        if (i < line && !(spacing(text[i - 1]) && !spacing(text[i]))) continue;
        kept = i;
        while (kept > 0 && spacing(text[kept - 1])) kept--;
        if ((float)kept * advance <= max_width) best = i;
    }
    return best >= 0 ? best : fit;
}

static MEGLER_CB void s_text_widths(void *user, const uint16_t *text, int count, const megler_gfx_paint *paint, void *typeface, float *out)
{
    int i;
    (void)user;
    (void)text;
    (void)typeface;
    for (i = 0; i < count; i++) out[i] = advance_of(paint);
}

static MEGLER_CB void s_draw_text(void *user, void *canvas, const uint16_t *text, int count, float x, float y, const megler_gfx_paint *paint, void *typeface,
                        void *shader)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    float advance = advance_of(paint), width = (float)count * advance;
    spoints p;
    int i;
    (void)user;
    (void)typeface;
    if (paint->text_align == MEGLER_GFX_ALIGN_CENTER) x -= width / 2;
    else if (paint->text_align == MEGLER_GFX_ALIGN_RIGHT) x -= width;
    memset(&p, 0, sizeof(p));
    for (i = 0; i < count; i++)
        if (inked(text[i])) points_rect(&p, x + (float)i * advance, y - 0.7f * paint->text_size, x + (float)i * advance + box_width(paint), y);
    mask_fill(v, &p, MEGLER_GFX_WINDING);
    if (shaded(shader)) mask_shade(v, paint, (const sshader *)shader);
    else mask_paint(v, source_of(v, paint, (const sshader *)shader), paint->blend);
    points_free(&p);
}

/* The glyphs' outlines: each box that s_draw_text fills, as a closed figure of four lines, clockwise on the screen. */
static MEGLER_CB bool s_text_path(void *user, const uint16_t *text, int count, float x, float y, const megler_gfx_paint *paint, void *typeface,
                                  megler_gfx_write write, void *sink)
{
    float advance = advance_of(paint), width = (float)count * advance;
    int i;
    (void)user;
    (void)typeface;
    if (paint->text_align == MEGLER_GFX_ALIGN_CENTER) x -= width / 2;
    else if (paint->text_align == MEGLER_GFX_ALIGN_RIGHT) x -= width;
    for (i = 0; i < count; i++) {
        float l = x + (float)i * advance, r = l + box_width(paint), t = y - 0.7f * paint->text_size;
        float figure[] = { MEGLER_GFX_PATH_MOVE, l, t, MEGLER_GFX_PATH_LINE, r, t, MEGLER_GFX_PATH_LINE, r, y, MEGLER_GFX_PATH_LINE, l, y, MEGLER_GFX_PATH_CLOSE };
        if (inked(text[i]) && !write(sink, figure, sizeof(figure))) return false;
    }
    return true;
}

/* ---------------------------------------------------- typefaces, shaders */

typedef struct sface {
    int weight;
    bool italic;
} sface;

static void *face_new(int weight, bool italic)
{
    sface *f = (sface *)mg_alloc(sizeof(*f));
    f->weight = weight;
    f->italic = italic;
    return f;
}

static MEGLER_CB void *s_typeface_create(void *user, const char *family, int generic, int weight, bool italic)
{
    (void)user;
    (void)family;
    (void)generic;
    return face_new(weight, italic);
}

static MEGLER_CB void *s_typeface_derive(void *user, void *typeface, int weight, bool italic)
{
    (void)user;
    (void)typeface;
    return face_new(weight, italic);
}

/* A font file is known by how it begins: TrueType, OpenType with CFF, a collection. */
static MEGLER_CB void *s_typeface_from_data(void *user, const void *data, size_t size)
{
    static const char *const magic[] = { "\0\1\0\0", "OTTO", "true", "ttcf" };
    size_t i;
    (void)user;
    if (!data || size < 12) return NULL;
    for (i = 0; i < MG_COUNT(magic); i++)
        if (memcmp(data, magic[i], 4) == 0) return face_new(400, false);
    return NULL;
}

static void *shader_new(u32 premultiplied_color)
{
    sshader *s = (sshader *)mg_alloc(sizeof(*s));
    s->color = premultiplied_color;
    s->at = NULL;
    s->same_along_x = false;
    return s;
}

static MEGLER_CB void *s_shader_linear(void *user, float x0, float y0, float x1, float y1, const uint32_t *colors, const float *positions, int count, int tile)
{
    (void)user;
    (void)x0;
    (void)y0;
    (void)x1;
    (void)y1;
    (void)positions;
    (void)tile;
    return count > 0 ? shader_new(premultiplied(colors[0])) : NULL;
}

static MEGLER_CB void *s_shader_radial(void *user, float cx, float cy, float radius, const uint32_t *colors, const float *positions, int count, int tile)
{
    (void)radius;
    return s_shader_linear(user, cx, cy, 0, 0, colors, positions, count, tile);
}

static MEGLER_CB void *s_shader_sweep(void *user, float cx, float cy, const uint32_t *colors, const float *positions, int count)
{
    return s_shader_linear(user, cx, cy, 0, 0, colors, positions, count, 0);
}

static MEGLER_CB void *s_shader_bitmap(void *user, const megler_gfx_image *image, int tile)
{
    (void)user;
    (void)tile;
    return image && image->pixels && image->width > 0 && image->height > 0 ? shader_new(mg_rd32(image->pixels)) : NULL;
}

static MEGLER_CB void s_shader_matrix(void *user, void *shader, const float *matrix)
{
    (void)user;
    (void)shader;
    (void)matrix;
}

static MEGLER_CB void s_shader_free(void *user, void *shader)
{
    (void)user;
    free(shader);
}

/* -------------------------------------------------------------------- PNG */

static const u8 k_png[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };

typedef struct spng {
    u32 w, h, depth, type, channels;
    const u8 *palette, *transparent;
    u32 colors, ntransparent;
} spng;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | (u32)p[3]; }

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

/* The file's first chunk: what kind of picture it is, and whether it is one this reads. */
static bool png_header(const u8 *d, size_t n, spng *p)
{
    static const u8 channels[7] = { 1, 0, 3, 1, 2, 0, 4 };
    memset(p, 0, sizeof(*p));
    if (!d || n < 33 || memcmp(d, k_png, 8) != 0 || be32(d + 8) != 13 || memcmp(d + 12, "IHDR", 4) != 0) return false;
    p->w = be32(d + 16);
    p->h = be32(d + 20);
    p->depth = d[24];
    p->type = d[25];
    /* d[26], d[27]: the only compression and filter methods there are; d[28]: interlaced, which is not read. */
    if (d[26] || d[27] || d[28] || p->type > 6 || !channels[p->type]) return false;
    if (p->depth != 8 && p->depth != 16 && !((p->type == 0 || p->type == 3) && (p->depth == 1 || p->depth == 2 || p->depth == 4))) return false;
    if (p->type == 3 && p->depth == 16) return false;
    /* A limit on the size, so that no count of bytes below can outgrow a 32-bit size. */
    if (!p->w || !p->h || p->w > 32767 || p->h > 32767 || (u64)p->w * p->h > ((u64)1 << 26)) return false;
    p->channels = channels[p->type];
    return true;
}

/* One sample of a row: `index` counts samples, of `depth` bits each, the first in the highest bits. */
static u32 png_sample(const u8 *row, u32 index, u32 depth)
{
    u32 bit;
    if (depth == 8) return row[index];
    if (depth == 16) return (u32)row[2 * index] << 8 | row[2 * index + 1];
    bit = index * depth;
    return (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1);
}

/* The picture as R, G, B, A bytes, not premultiplied, top row first; NULL when the file is damaged or not one this reads. */
static u8 *png_read(const u8 *d, size_t n, spng *p)
{
    u8 *packed = NULL, *raw = NULL, *out = NULL, *o;
    size_t at = 8, npacked = 0, line, total;
    uLongf got;
    u32 x, y, i, bpp, key[3] = { 0, 0, 0 }, top;
    bool keyed = false, ok = false;
    if (!png_header(d, n, p)) return NULL;
    while (at + 12 <= n) {
        u32 len = be32(d + at);
        const u8 *type = d + at + 4, *data = d + at + 8;
        if (len > n - at - 12) goto done;
        if (memcmp(type, "IDAT", 4) == 0) {
            packed = (u8 *)mg_realloc(packed, npacked + len + 1);
            memcpy(packed + npacked, data, len);
            npacked += len;
        } else if (memcmp(type, "PLTE", 4) == 0) {
            p->palette = data;
            p->colors = len / 3;
        } else if (memcmp(type, "tRNS", 4) == 0) {
            p->transparent = data;
            p->ntransparent = len;
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        at += 12 + (size_t)len;
    }
    if (!packed || (p->type == 3 && !p->colors)) goto done;
    line = ((size_t)p->w * p->channels * p->depth + 7) / 8;
    total = (line + 1) * p->h;
    raw = (u8 *)malloc(total);
    out = (u8 *)malloc((size_t)p->w * p->h * 4);
    if (!raw || !out) goto done;
    got = (uLongf)total;
    if (uncompress(raw, &got, packed, (uLong)npacked) != Z_OK || got != total) goto done;
    /* Each row was stored as its difference from what is to its left and above, in one of five ways. */
    bpp = p->channels * p->depth / 8;
    if (!bpp) bpp = 1;
    for (y = 0; y < p->h; y++) {
        u8 *row = raw + (size_t)y * (line + 1) + 1, how = row[-1];
        const u8 *up = y ? row - (line + 1) : NULL;
        if (how > 4) goto done;
        for (i = 0; i < line; i++) {
            int a = i >= bpp ? row[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0, pa, pb, pc, guess = 0;
            if (how == 1) guess = a;
            else if (how == 2) guess = b;
            else if (how == 3) guess = (a + b) / 2;
            else if (how == 4) {
                pa = abs(b - c);
                pb = abs(a - c);
                pc = abs(a + b - 2 * c);
                guess = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            row[i] = (u8)(row[i] + guess);
        }
    }
    /* One colour can be named as transparent for pictures without an alpha channel or a palette. */
    if (p->transparent && p->type == 0 && p->ntransparent >= 2) {
        key[0] = (u32)p->transparent[0] << 8 | p->transparent[1];
        keyed = true;
    } else if (p->transparent && p->type == 2 && p->ntransparent >= 6) {
        for (i = 0; i < 3; i++) key[i] = (u32)p->transparent[2 * i] << 8 | p->transparent[2 * i + 1];
        keyed = true;
    }
    top = p->depth == 16 ? 8 : 0;
    for (y = 0; y < p->h; y++) {
        const u8 *row = raw + (size_t)y * (line + 1) + 1;
        o = out + (size_t)y * p->w * 4;
        for (x = 0; x < p->w; x++, o += 4) {
            u32 v[4] = { 0, 0, 0, 255 };
            if (p->type == 3) {
                u32 index = png_sample(row, x, p->depth);
                if (index < p->colors) {
                    v[0] = p->palette[3 * index];
                    v[1] = p->palette[3 * index + 1];
                    v[2] = p->palette[3 * index + 2];
                }
                if (p->transparent && index < p->ntransparent) v[3] = p->transparent[index];
            } else if (p->type == 0 || p->type == 4) {
                u32 grey = png_sample(row, x * p->channels, p->depth);
                if (keyed && grey == key[0]) v[3] = 0;
                v[0] = v[1] = v[2] = p->depth < 8 ? grey * 255 / ((1u << p->depth) - 1) : grey >> top;
                if (p->type == 4) v[3] = png_sample(row, x * 2 + 1, p->depth) >> top;
            } else {
                for (i = 0; i < p->channels; i++) v[i] = png_sample(row, x * p->channels + i, p->depth);
                if (keyed && v[0] == key[0] && v[1] == key[1] && v[2] == key[2]) v[3] = 0;
                for (i = 0; i < p->channels; i++) v[i] >>= top;
            }
            for (i = 0; i < 4; i++) o[i] = (u8)v[i];
        }
    }
    ok = true;
done:
    free(packed);
    free(raw);
    if (!ok) {
        free(out);
        out = NULL;
    }
    return out;
}

/*
 * An icon file (.ico), as BitmapFactory reads one and the shell's decoder (WIC) does: its largest picture, a PNG or a
 * bitmap of 32 or 24 bits a pixel (its height doubled for the mask after it, its rows from the bottom). Fennec's search
 * engines carry their icons so, as "data:image/png" that are icon files. Where the picture's bytes are, and its size.
 */
static bool ico_entry(const u8 *d, size_t size, const u8 **at, size_t *len, int *w, int *h)
{
    unsigned n, i, best = 0, best_area = 0;
    if (size < 6 || d[0] || d[1] || d[2] != 1 || d[3]) return false;
    n = (unsigned)d[4] | (unsigned)d[5] << 8;
    if (!n || 6 + 16 * (size_t)n > size) return false;
    for (i = 0; i < n; i++) {
        const u8 *e = d + 6 + 16 * i;
        unsigned ew = e[0] ? e[0] : 256, eh = e[1] ? e[1] : 256;
        u32 elen = mg_rd32(e + 8), eoff = mg_rd32(e + 12);
        if ((size_t)eoff + elen > size || elen < 8) continue;
        if (ew * eh > best_area) {
            best_area = ew * eh;
            best = i + 1;
            *at = d + eoff;
            *len = elen;
            *w = (int)ew;
            *h = (int)eh;
        }
    }
    return best != 0;
}

/* A bitmap of an icon (ico_entry) into RGBA, `w` by `h`: 32 bits a pixel with its alpha, or 24 with none. */
static u8 *ico_bitmap(const u8 *b, size_t len, int w, int h)
{
    u32 head, bits;
    size_t row;
    u8 *rgba;
    int x, y;
    if (len < 40 || (head = mg_rd32(b)) < 40 || head > len) return NULL;
    bits = (u32)b[14] | (u32)b[15] << 8;
    if (bits != 32 && bits != 24) return NULL;
    row = ((size_t)w * bits / 8 + 3) & ~(size_t)3;
    if (head + row * (size_t)h > len) return NULL;
    rgba = (u8 *)malloc((size_t)w * (size_t)h * 4);
    if (!rgba) return NULL;
    for (y = 0; y < h; y++) {
        const u8 *in = b + head + row * (size_t)(h - 1 - y);
        for (x = 0; x < w; x++, in += bits / 8) {
            u8 *o = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
            o[0] = in[2];
            o[1] = in[1];
            o[2] = in[0];
            o[3] = bits == 32 ? in[3] : 255;
        }
    }
    return rgba;
}

static MEGLER_CB bool s_image_size(void *user, const void *data, size_t size, int *width, int *height)
{
    spng p;
    const u8 *at;
    size_t len;
    (void)user;
    if (ico_entry((const u8 *)data, size, &at, &len, width, height)) {
        if (png_header(at, len, &p)) {
            *width = (int)p.w;
            *height = (int)p.h;
        }
        return true;
    }
    if (!png_header((const u8 *)data, size, &p)) return false;
    *width = (int)p.w;
    *height = (int)p.h;
    return true;
}

static MEGLER_CB bool s_image_decode(void *user, const void *data, size_t size, void *pixels, int width, int height, int stride)
{
    spng p;
    u8 *rgba;
    const u8 *at;
    size_t len;
    int x, y, iw, ih;
    (void)user;
    if (!pixels || width <= 0 || height <= 0) return false;
    if (ico_entry((const u8 *)data, size, &at, &len, &iw, &ih)) {
        rgba = png_read(at, len, &p);
        if (!rgba && (rgba = ico_bitmap(at, len, iw, ih)) != NULL) {
            p.w = (u32)iw;
            p.h = (u32)ih;
        }
    } else {
        rgba = png_read((const u8 *)data, size, &p);
    }
    if (!rgba) return false;
    for (y = 0; y < height; y++) {
        const u8 *row = rgba + (size_t)(((i64)(2 * y + 1) * p.h) / (2 * (i64)height)) * p.w * 4;
        u8 *out = (u8 *)pixels + (size_t)y * (size_t)stride;
        for (x = 0; x < width; x++) {
            const u8 *in = row + (size_t)(((i64)(2 * x + 1) * p.w) / (2 * (i64)width)) * 4;
            mg_wr32(out + 4 * (size_t)x, premultiplied((u32)in[3] << 24 | (u32)in[0] << 16 | (u32)in[1] << 8 | in[2]));
        }
    }
    free(rgba);
    return true;
}

/* A chunk into a file being put together: its length, its name, its bytes, and the checksum of the last two. */
static size_t png_chunk(u8 *out, const char *type, const u8 *data, u32 len)
{
    put32(out, len);
    memcpy(out + 4, type, 4);
    if (len) memcpy(out + 8, data, len);
    /* (zlib's crc32 takes a null pointer as "start again", so a chunk without bytes passes one that is not.) */
    put32(out + 8 + len, (u32)crc32(crc32(0, (const Bytef *)type, 4), data ? data : (const Bytef *)type, len));
    return 12 + (size_t)len;
}

static MEGLER_CB bool s_image_encode(void *user, const void *pixels, int width, int height, int stride, int format, int quality, megler_gfx_write write, void *sink)
{
    size_t line = (size_t)width * 4 + 1, nraw = line * (size_t)height, at;
    u8 *raw, *packed = NULL, *out = NULL, head[13];
    uLongf npacked;
    bool ok = false;
    int x, y;
    (void)user;
    (void)format;
    (void)quality;
    if (!pixels || width <= 0 || height <= 0 || !write) return false;
    raw = (u8 *)malloc(nraw);
    if (!raw) return false;
    for (y = 0; y < height; y++) {
        u8 *row = raw + (size_t)y * line;
        *row++ = 0;
        for (x = 0; x < width; x++, row += 4) {
            u32 c = unpremultiplied(mg_rd32((const u8 *)pixels + (size_t)y * (size_t)stride + 4 * (size_t)x));
            row[0] = (u8)(c >> 16);
            row[1] = (u8)(c >> 8);
            row[2] = (u8)c;
            row[3] = (u8)(c >> 24);
        }
    }
    npacked = compressBound((uLong)nraw);
    packed = (u8 *)malloc(npacked);
    out = packed ? (u8 *)malloc(8 + 25 + 12 + npacked + 12) : NULL;
    if (out && compress(packed, &npacked, raw, (uLong)nraw) == Z_OK) {
        memcpy(out, k_png, 8);
        put32(head, (u32)width);
        put32(head + 4, (u32)height);
        head[8] = 8;                   /* bits a sample */
        head[9] = 6;                   /* colour type: red, green, blue, alpha */
        head[10] = head[11] = head[12] = 0;
        at = 8;
        at += png_chunk(out + at, "IHDR", head, 13);
        at += png_chunk(out + at, "IDAT", packed, (u32)npacked);
        at += png_chunk(out + at, "IEND", NULL, 0);
        ok = write(sink, out, at);
    }
    free(raw);
    free(packed);
    free(out);
    return ok;
}

static MEGLER_CB void s_bitmap_gone(void *user, uint32_t id)
{
    (void)user;
    (void)id;
}

/* ------------------------------------------------------------------- BMP */

static void put16le(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static void put32le(u8 *p, u32 v)
{
    put16le(p, v);
    put16le(p + 2, v >> 16);
}

bool mg_gfx_write_bmp(const char *host_path, const void *pixels, int width, int height, int stride)
{
    size_t line, size;
    u8 *out, *row;
    bool ok;
    int x, y;
    if (!host_path || !pixels || width <= 0 || height <= 0) return false;
    /* Rows are padded to four bytes and stored bottom row first, which is the form everything reads. */
    line = ((size_t)width * 3 + 3) & ~(size_t)3;
    size = 54 + line * (size_t)height;
    out = (u8 *)calloc(1, size);
    if (!out) return false;
    out[0] = 'B';
    out[1] = 'M';
    put32le(out + 2, (u32)size);
    put32le(out + 10, 54);
    put32le(out + 14, 40);
    put32le(out + 18, (u32)width);
    put32le(out + 22, (u32)height);
    put16le(out + 26, 1);
    put16le(out + 28, 24);
    put32le(out + 34, (u32)(line * (size_t)height));
    put32le(out + 38, 2835);           /* 72 dots an inch, in dots a metre */
    put32le(out + 42, 2835);
    for (y = 0; y < height; y++) {
        row = out + 54 + line * (size_t)(height - 1 - y);
        for (x = 0; x < width; x++) {
            u32 c = unpremultiplied(mg_rd32((const u8 *)pixels + (size_t)y * (size_t)stride + 4 * (size_t)x));
            row[3 * x] = (u8)c;
            row[3 * x + 1] = (u8)(c >> 8);
            row[3 * x + 2] = (u8)(c >> 16);
        }
    }
    ok = mg_file_write_all(host_path, out, size);
    free(out);
    return ok;
}

bool mg_gfx_standin_pixels(void *canvas, const void **pixels, int *width, int *height, int *stride)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    if (!v) return false;
    *pixels = v->px;
    *width = v->w;
    *height = v->h;
    *stride = v->stride;
    return true;
}

/* ---------------------------------------------------------------- the host */

/* The canvas's matrix (x' = m0 x + m1 y + m2, y' = m3 x + m4 y + m5), for a shell that draws some things itself. */
bool mg_gfx_standin_matrix(void *canvas, float *m)
{
    scanvas *v = (scanvas *)canvas;
    if (!v) return false;
    memcpy(m, state(v)->m, sizeof(float) * 6);
    return true;
}

/*
 * A coverage mask -- `mw` x `mh` bytes, `pitch` apart, 255 all covered -- drawn with its top left at pixel (x, y) in the
 * paint's colour (or the shader's), by the paint's blend, through the clip, the cut-out rectangles and the layers' alpha:
 * a shell's glyphs, rendered smooth (app/bb10/gfx.c).
 */
void mg_gfx_standin_coverage(void *canvas, const uint8_t *mask, int mw, int mh, int pitch, int x, int y, const megler_gfx_paint *paint, void *shader)
{
    if (canvas) pend_out((scanvas *)canvas);
    scanvas *v = (scanvas *)canvas;
    const sstate *s;
    u32 c;
    i32 i, j, x0, y0, x1, y1;
    if (!v || !mask) return;
    s = state(v);
    c = source_of(v, paint, (const sshader *)shader);
    x0 = x < s->clip[0] ? s->clip[0] : x;
    y0 = y < s->clip[1] ? s->clip[1] : y;
    x1 = x + mw > s->clip[2] ? s->clip[2] : x + mw;
    y1 = y + mh > s->clip[3] ? s->clip[3] : y + mh;
    for (j = y0; j < y1; j++) {
        const u8 *m = mask + (size_t)(j - y) * (size_t)pitch;
        u8 *row = v->px + (size_t)j * (size_t)v->stride;
        for (i = x0; i < x1; i++) {
            u32 cov = m[i - x];
            if (!cov) continue;
            if ((s->cuts && cut_out(s, i, j)) || !path_clip_contains(s, i, j)) continue;
            if (shaded(shader)) c = shade_of(v, paint, (const sshader *)shader, i + 0.5, j + 0.5);
            mg_wr32(row + 4 * (size_t)i, blended(paint->blend, cov == 255 ? c : faded(c, cov), mg_rd32(row + 4 * (size_t)i)));
        }
    }
}

const megler_gfx_host *mg_gfx_standin(void)
{
    static const megler_gfx_host host = {
        .canvas_new = s_canvas_new,
        .canvas_free = s_canvas_free,
        .flush = s_flush,
        .touched = s_touched,
        .save = s_save,
        .save_layer = s_save_layer,
        .save_layer_blur = s_save_layer_blur,
        .restore = s_restore,
        .set_matrix = s_set_matrix,
        .clip_rect = s_clip_rect,
        .clip_path = s_clip_path,
        .draw_color = s_draw_color,
        .draw_rect = s_draw_rect,
        .draw_round_rect = s_draw_round_rect,
        .draw_oval = s_draw_oval,
        .draw_path = s_draw_path,
        .draw_bitmap = s_draw_bitmap,
        .draw_text = s_draw_text,
        .text_measure = s_text_measure,
        .text_metrics = s_text_metrics,
        .text_bounds = s_text_bounds,
        .text_break = s_text_break,
        .text_widths = s_text_widths,
        .text_path = s_text_path,
        .typeface_create = s_typeface_create,
        .typeface_derive = s_typeface_derive,
        .typeface_from_data = s_typeface_from_data,
        .shader_linear = s_shader_linear,
        .shader_radial = s_shader_radial,
        .shader_sweep = s_shader_sweep,
        .shader_bitmap = s_shader_bitmap,
        .shader_matrix = s_shader_matrix,
        .shader_free = s_shader_free,
        .image_size = s_image_size,
        .image_decode = s_image_decode,
        .image_encode = s_image_encode,
        .bitmap_gone = s_bitmap_gone,
    };
    return &host;
}
