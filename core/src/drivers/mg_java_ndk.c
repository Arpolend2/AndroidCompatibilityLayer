/*
 * The NDK's functions that are about the framework's Java objects, for the
 * native libraries of a Java app. The rest of the NDK is in ndk/ and needs no
 * Java; these need the Java driver's framework under them, and answer "bad
 * parameter" for anything that is not one of its objects.
 *
 * libjnigraphics: AndroidBitmap_getInfo, AndroidBitmap_lockPixels,
 * AndroidBitmap_unlockPixels on an android.graphics.Bitmap. The Bitmap's
 * pixels are the core's own memory (mg_java_gfx.c), kept as B, G, R, A,
 * premultiplied; native code is promised ANDROID_BITMAP_FORMAT_RGBA_8888, so
 * a lock turns the memory to that order where it lies and the unlock turns
 * it back and takes the bitmap as changed (mg_java_gfx_lock_rgba). Every
 * Bitmap is 32 bits a pixel here whatever its Config says, and that is the
 * format reported: code that asks for the format first, as the NDK's
 * documentation has it do, is told the truth.
 *
 * libandroid: ANativeWindow_fromSurface on the framework's Surface of a
 * SurfaceView (its meglerView) or of a SurfaceTexture (its meglerTexture): a
 * window of the view's surface or of the texture, below. A Surface a driver
 * made carries its window as it always did. And AAssetManager_fromJava on
 * the framework's AssetManager: the app's own is the app's asset manager,
 * another package's a manager of that package's APKs (at the end).
 */
#include "../bionic/mg_bionic.h"
#include "../dvm/mg_dvm_internal.h"
#include "../ndk/mg_egl.h"
#include "../ndk/mg_ndk.h"
#include "../zip/mg_zip.h"
#include "mg_java.h"
#include "mg_java_gfx.h"
#include "mg_java_gl.h"

enum { G_BITMAP_OK = 0, G_BITMAP_BAD_PARAMETER = -1, G_BITMAP_JNI_EXCEPTION = -2 };
enum { G_BITMAP_FORMAT_RGBA_8888 = 1 };

/*
 * Window input queues keep their Java owner rooted until Window reports
 * onInputQueueDestroyed. The native queue itself is consumed by guest code.
 */
#define MAX_JAVA_INPUT_QUEUES 8
typedef struct java_input_queue {
    mg_input_queue *queue;
    mg_jobj *owner;
} java_input_queue;

static java_input_queue g_java_input_queues[MAX_JAVA_INPUT_QUEUES];
static mg_lock g_java_input_queue_lock = MG_LOCK_INIT;
static bool g_java_input_queue_roots;

/* AndroidBitmapInfo. */
typedef struct g_bitmap_info {
    u32 width, height, stride;
    i32 format;
    u32 flags;                         /* 0: premultiplied alpha, no hardware buffer */
} g_bitmap_info;

/* The core's bitmap of an android.graphics.Bitmap: its field mNative; 0 for anything else, and for a recycled one. */
static i64 bitmap_of(mg_jobj *bitmap)
{
    mg_jvalue v;
    v.j = 0;
    if (!bitmap || !bitmap->dvm || !mg_dvm_instance_of(bitmap, "android/graphics/Bitmap")) return 0;
    if (!mg_dvm_get_field(bitmap, "mNative", &v)) mg_dvm_clear_pending();
    return v.j;
}

static int g_bitmap_get_info(void *env, mg_jobj *bitmap, g_bitmap_info *info)
{
    mg_java_gfx_bitmap b;
    i64 bm = bitmap_of(bitmap);
    (void)env;
    if (!bm || !mg_java_gfx_bitmap_info(bm, &b)) return G_BITMAP_BAD_PARAMETER;
    if (info) {
        info->width = (u32)b.width;
        info->height = (u32)b.height;
        info->stride = (u32)b.stride;
        info->format = G_BITMAP_FORMAT_RGBA_8888;
        info->flags = 0;
    }
    return G_BITMAP_OK;
}

static int g_bitmap_lock(void *env, mg_jobj *bitmap, void **address)
{
    mg_java_gfx_bitmap b;
    i64 bm = bitmap_of(bitmap);
    (void)env;
    if (address) *address = NULL;
    if (!bm) return G_BITMAP_BAD_PARAMETER;
    if (!mg_java_gfx_lock_rgba(bm, &b)) return G_BITMAP_JNI_EXCEPTION;
    if (address) *address = b.pixels;
    return G_BITMAP_OK;
}

static int g_bitmap_unlock(void *env, mg_jobj *bitmap)
{
    i64 bm = bitmap_of(bitmap);
    (void)env;
    if (!bm) return G_BITMAP_BAD_PARAMETER;
    mg_java_gfx_unlock_rgba(bm);
    return G_BITMAP_OK;
}

/* ------------------------------------------- the window of a SurfaceView's surface
 *
 * What ANativeWindow_fromSurface gives for a SurfaceView's Surface: a window of the view's surface as it is now, as on
 * Android, where the window is the Surface's native object while the surface lasts. The same window for every call while the
 * surface is there (each call a reference of the caller's); its size the surface's, following surfaceChanged (the view's
 * mSurfaceW and mSurfaceH, set before the callbacks), unless ANativeWindow_setBuffersGeometry asked for another; its format the
 * holder's (OPAQUE, the overlay's default, is RGBX_8888). When the surface is destroyed -- told by EGLNative.forget after the
 * surfaceDestroyed callbacks -- the window is no longer valid, for good: what it is asked answers NO_INIT, a swap of an EGL
 * surface on it fails with EGL_BAD_NATIVE_WINDOW, a lock is refused; it is freed when native code lets go of its last reference.
 * A surface that comes back is a new window.
 *
 * Drawn on with EGL (ndk/mg_egl.c's eglCreateWindowSurface), the window's EGL surface is mg_java_gl.c's: a pbuffer under the
 * view's hole, composed into the window as the frames of an EGL surface made from Java on the view are. Drawn on in software
 * (ANativeWindow_lock, unlockAndPost), the buffer is memory of the window's own, kept from one frame to the next as Android's
 * is in effect (it copies the last frame back); a post turns it into one of two Bitmaps in turn, B, G, R, A, opaque, and hands
 * that to the view as a whole frame (SurfaceView.meglerPostBitmap, which the camera's preview uses too), which the view draws in
 * its place scaled to it. Posts are paced at sixty a second, as a swap is.
 *
 * A SurfaceTexture's Surface (a TextureView's, or one an app made) has a window of the texture: its size the texture's default
 * buffer size, its format RGBA_8888 (or YV12 where native code asks for that: yv12_size), valid until the texture is released. Its frames go to the texture through the framework's
 * way in for a native producer's frame (SurfaceTexture.meglerPostRgba): an EGL surface on it is a pbuffer on no view whose frame
 * is read back at each swap, R, G, B, A, and handed over the right way up; a software buffer is handed over as R, G, B, A.
 */

#define MAX_WINDOWS 16
#define NW_GONE (-19)                  /* status_t NO_INIT */
#define NW_BAD_VALUE (-22)
#define NW_INVALID_OPERATION (-38)
enum { FORMAT_RGBA_8888 = 1, FORMAT_RGBX_8888 = 2, FORMAT_RGB_565 = 4, FORMAT_YV12 = 0x32315659 };

/*
 * HAL_PIXEL_FORMAT_YV12, which a software decoder may ask a window for (ANativeWindow_setBuffersGeometry) and write its
 * pictures into as they come out of it, as Android's gralloc lays them out: the luma, `stride` bytes a row (the width
 * rounded up to 16), then V and U at half the size both ways, their rows the half stride rounded up to 16. TikTok Lite's
 * own decoder's first videos asked for RGBA here, were given it, and its pictures never came: the window said RGBA_8888.
 */
static i32 yv12_chroma_stride(i32 stride) { return ((stride / 2) + 15) & ~15; }
static size_t yv12_size(i32 stride, i32 height) { return (size_t)stride * (size_t)height + 2 * (size_t)yv12_chroma_stride(stride) * (size_t)((height + 1) / 2); }

typedef struct view_window {
    mg_nwindow base;                   /* first: what native code holds */
    mg_jobj *view;                     /* the SurfaceView (a root of the collector's), or NULL for a SurfaceTexture's window */
    mg_jobj *texture;                  /* the SurfaceTexture (a root); NULL for a SurfaceView's; both NULL: a free slot */
    volatile i32 valid;                /* until the view's surface is destroyed (a texture's: released) */
    volatile i32 egl;                  /* EGL window surfaces on it now */
    volatile i32 locked;
    bool drawn_said;
    u8 *pixels;                        /* the software buffer, rows top first */
    size_t pixels_size;
    i32 bw, bh, bformat, bstride;      /* as it was last locked (bstride: YV12's luma rows) */
    mg_jobj *bitmaps[2];               /* roots: the posted buffer goes to the view in these, in turn */
    int next;
    u8 *rgba;                          /* a texture's buffer turned to R, G, B, A for it, when it is not that already */
    size_t rgba_size;
    u64 due;                           /* when the next post may return */
    u32 posts;                         /* frames posted since the last line about them (texture_said) */
    u64 said_at;                       /* when that line was written, 0 before the first */
    bool failed_said;                  /* a post that threw has been said */
} view_window;

/* An EGL window surface on such a window: mg_java_gl.c's, and the window it is on. */
typedef struct view_surface {
    view_window *w;
    void *gl;
} view_surface;

static view_window g_windows[MAX_WINDOWS];
static mg_lock g_windows_lock = MG_LOCK_INIT;
static bool g_windows_rooted;

/* The fields of the overlay's SurfaceView the windows read, by their slots (any thread may ask a window its size). */
static struct {
    volatile i32 state;                /* 0 not looked for, 1 found, 2 not there */
    u32 created, width, height, format;
} SV;

/* And the framework's SurfaceTexture's: its default buffer size and whether it is released. */
static struct {
    volatile i32 state;
    u32 width, height, released;
} ST;

static bool surface_texture_fields(void)
{
    if (!ST.state) {
        mg_dvm_class *c = mg_dvm_find_class("android/graphics/SurfaceTexture");
        mg_dvm_field *width = c ? mg_dvm_find_field(c, "mW", false) : NULL, *height = c ? mg_dvm_find_field(c, "mH", false) : NULL;
        mg_dvm_field *released = c ? mg_dvm_find_field(c, "mReleased", false) : NULL;
        bool ok = width && height && released;
        if (!c) mg_dvm_clear_pending();
        if (ok) {
            ST.width = width->slot;
            ST.height = height->slot;
            ST.released = released->slot;
        } else {
            mg_warn("java: the framework's SurfaceTexture has no mW, mH or mReleased: native code is given no window of one");
        }
        mg_atomic_xchg(&ST.state, ok ? 1 : 2);
    }
    return ST.state == 1;
}

/* What a window is of: its SurfaceView, or its SurfaceTexture. */
static mg_jobj *owner_of(const view_window *w) { return w->view ? w->view : w->texture; }

static bool surface_view_fields(void)
{
    if (!SV.state) {
        mg_dvm_class *c = mg_dvm_find_class("android/view/SurfaceView");
        mg_dvm_field *created = c ? mg_dvm_find_field(c, "mCreated", false) : NULL, *width = c ? mg_dvm_find_field(c, "mSurfaceW", false) : NULL;
        mg_dvm_field *height = c ? mg_dvm_find_field(c, "mSurfaceH", false) : NULL, *format = c ? mg_dvm_find_field(c, "mFormat", false) : NULL;
        bool ok = created && width && height && format;
        if (!c) mg_dvm_clear_pending();
        if (ok) {
            SV.created = created->slot;
            SV.width = width->slot;
            SV.height = height->slot;
            SV.format = format->slot;
        } else {
            mg_warn("java: the framework's SurfaceView has no mCreated, mSurfaceW, mSurfaceH or mFormat: native code is given no window of one");
        }
        mg_atomic_xchg(&SV.state, ok ? 1 : 2);
    }
    return SV.state == 1;
}

static void vw_size(const mg_nwindow *b, int *width, int *height)
{
    const view_window *w = (const view_window *)b;
    mg_jvalue *slots = mg_dvm_slots(owner_of(w));
    i32 sw = w->view ? slots[SV.width].i : slots[ST.width].i, sh = w->view ? slots[SV.height].i : slots[ST.height].i;
    if (sw > 0 && sh > 0) {
        *width = sw;
        *height = sh;
    }
}

/* (A texture's window goes with the texture's release, which is for good.) */
static bool vw_valid(const mg_nwindow *b)
{
    const view_window *w = (const view_window *)b;
    return w->valid != 0 && (!w->texture || !mg_dvm_slots(w->texture)[ST.released].z);
}

/* A frame for a texture: w x h, R, G, B, A, rows bottom first when `flip` (as OpenGL reads them), handed to it. */
/* A frame posted to a texture: false when the texture's Java threw, which is said once for each `said` (nothing else would). */
static bool post_rgba(mg_jobj *texture, const void *rgba, int width, int height, bool flip, i64 timestamp, bool *said)
{
    mg_jvalue args[5];
    mg_dvm_class *cls = mg_dvm_find_class("android/graphics/SurfaceTexture");
    memset(args, 0, sizeof(args));
    args[0].j = (i64)(mg_addr)rgba;
    args[1].i = width;
    args[2].i = height;
    args[3].z = flip;
    args[4].j = timestamp;
    if (cls && mg_dvm_find_method(cls, "meglerPostRgba", "(JIIZJ)V", false)) {
        if (mg_dvm_call_virtual(texture, "meglerPostRgba", "(JIIZJ)V", args, NULL)) return true;
    } else {
        mg_dvm_clear_pending();
        mg_note_once("java: the framework DEX cannot carry a SurfaceTexture producer timestamp");
        if (mg_dvm_call_virtual(texture, "meglerPostRgba", "(JIIZ)V", args, NULL)) return true;
    }
    if (said && !*said) {
        char why[300];
        *said = true;
        mg_warn("java: a frame of %dx%d for a SurfaceTexture was not taken: %s", width, height, mg_dvm_describe_pending(why, sizeof(why)));
    }
    mg_dvm_clear_pending();
    return false;
}

static void *vw_egl_create(mg_nwindow *b, void *const *configs, int count)
{
    view_window *w = (view_window *)b;
    view_surface *s;
    void *gl;
    int width, height;
    if (w->locked) {
        mg_note_once("java: an EGL surface was asked for on a window locked for drawing in software: refused, as on Android");
        return NULL;
    }
    mg_nwindow_buffer_size(b, &width, &height);
    gl = mg_java_gl_window_surface(w->view, width, height, configs, count);
    if (!gl) return NULL;
    s = (view_surface *)mg_alloc(sizeof(*s));
    s->w = w;
    s->gl = gl;
    mg_atomic_add(&w->egl, 1);
    return s;
}

static void *vw_egl_handle(void *p, int *width, int *height) { return mg_java_gl_window_handle(((view_surface *)p)->gl, width, height); }

static bool vw_egl_swap(void *p)
{
    view_surface *s = (view_surface *)p;
    int width, height;
    if (!vw_valid(&s->w->base)) {
        mg_note_once("java: native code swapped an EGL surface whose window has gone (its SurfaceView's surface destroyed, or its SurfaceTexture released): "
                     "EGL_BAD_NATIVE_WINDOW, as on Android");
        return false;
    }
    mg_nwindow_buffer_size(&s->w->base, &width, &height);
    if (s->w->texture) {
        /*
         * A texture a TextureView shows has an id the shell keeps its frames under on the graphics processor
         * (SurfaceTexture.meglerGpuId; 0 for one an app samples with OpenGL itself): the frame goes there, nothing read back,
         * and the texture is told (meglerGpuFrame). Else, or where the shell refuses, the frame is read back for it as before.
         */
        mg_jvalue ret;
        int id = 0, fw, fh;
        const void *rgba;
        memset(&ret, 0, sizeof(ret));
        if (mg_java_gfx_textures()) {
            if (mg_dvm_call_virtual(s->w->texture, "meglerGpuId", "()I", NULL, &ret)) id = ret.i;
            else mg_dvm_clear_pending();
        }
        if (mg_java_gl_window_swap_texture(s->gl, width, height, id)) {
            mg_jvalue args[3];
            int gw = 0, gh = 0;
            mg_java_gl_window_handle(s->gl, &gw, &gh);
            args[0].i = id;
            args[1].i = gw;
            args[2].i = gh;
            if (!mg_dvm_call_virtual(s->w->texture, "meglerGpuFrame", "(III)V", args, NULL)) mg_dvm_clear_pending();
            return true;
        }
        /* (The frame read back is kept apart from the surface, which the swap may have replaced by one of a new size.) */
        rgba = mg_java_gl_window_pixels(s->gl, &fw, &fh);
        if (rgba) {
            i64 timestamp;
            if (!mg_egl_surface_presentation_time(&timestamp)) timestamp = (i64)mg_time_monotonic_ns();
            post_rgba(s->w->texture, rgba, fw, fh, true, timestamp, NULL);
        }
        return true;
    }
    mg_java_gl_window_swap(s->gl, width, height);
    return true;
}

static void vw_egl_destroy(void *p)
{
    view_surface *s = (view_surface *)p;
    mg_java_gl_window_destroy(s->gl);
    mg_atomic_add(&s->w->egl, -1);
    free(s);
}

/* ANativeWindow_Buffer, as the NDK lays it out. */
typedef struct anw_buffer {
    i32 width, height, stride, format;
    void *bits;
    u32 reserved[6];
} anw_buffer;

static int vw_lock(mg_nwindow *b, void *buffer, i32 *dirty)
{
    view_window *w = (view_window *)b;
    anw_buffer *out = (anw_buffer *)buffer;
    int width, height, format, bpp, stride;
    size_t need;
    bool kept;
    if (!out) return NW_BAD_VALUE;
    if (!vw_valid(b)) return NW_GONE;
    if (w->egl) {
        mg_note_once("java: ANativeWindow_lock on a window with an EGL surface on it: refused, as on Android");
        return NW_BAD_VALUE;
    }
    if (mg_atomic_xchg(&w->locked, 1)) return NW_INVALID_OPERATION;
    mg_nwindow_buffer_size(b, &width, &height);
    format = b->format == FORMAT_RGB_565 ? FORMAT_RGB_565 : b->format == FORMAT_RGBX_8888 ? FORMAT_RGBX_8888 : b->format == FORMAT_YV12 ? FORMAT_YV12
                                                                                                                                    : FORMAT_RGBA_8888;
    bpp = format == FORMAT_RGB_565 ? 2 : 4;
    stride = format == FORMAT_YV12 ? (width + 15) & ~15 : width;
    need = format == FORMAT_YV12 ? yv12_size(stride, height) : (size_t)width * (size_t)height * (size_t)bpp;
    kept = w->pixels && w->bw == width && w->bh == height && w->bformat == format;
    if (!kept) {
        if (w->pixels_size < need) {
            free(w->pixels);
            w->pixels = (u8 *)mg_alloc(need);
            w->pixels_size = need;
        }
        /* (A new YV12 buffer is black: luma 16, chroma 128; any other is zeros.) */
        if (format == FORMAT_YV12) {
            memset(w->pixels, 16, (size_t)stride * (size_t)height);
            memset(w->pixels + (size_t)stride * (size_t)height, 128, need - (size_t)stride * (size_t)height);
        } else {
            memset(w->pixels, 0, need);
        }
        w->bw = width;
        w->bh = height;
        w->bformat = format;
        w->bstride = stride;
    }
    out->width = width;
    out->height = height;
    out->stride = stride;
    out->format = format;
    out->bits = w->pixels;
    memset(out->reserved, 0, sizeof(out->reserved));
    /* What is to be drawn again: what was asked, where the last frame is still in the buffer; all of it where it is new. */
    if (dirty && !kept) {
        dirty[0] = dirty[1] = 0;
        dirty[2] = width;
        dirty[3] = height;
    }
    if (!w->drawn_said) {
        w->drawn_said = true;
        mg_info("java: native code draws a window of %s in software (ANativeWindow_lock): %dx%d, format %d (0x%x asked for), rows of %d", mg_dvm_class_name(owner_of(w)),
                width, height, format, (unsigned)b->format, stride);
    }
    return 0;
}

/*
 * A YV12 buffer's pictures into colour, R, G, B, A (or B, G, R, A for a bitmap), opaque: BT.601 at video range, which is
 * what Android's graphics processors take a YV12 buffer for (its dataspace not said), the factors in 256ths from tables as
 * in drivers/mg_java_media.c, a block of 2 x 2 pixels sharing its chroma.
 */
static void yv12_to_rgba(const u8 *src, i32 width, i32 height, i32 stride, u8 *dst, i32 dst_stride, bool bgra)
{
    const i32 cstride = yv12_chroma_stride(stride);
    const u8 *py = src, *pv = src + (size_t)stride * (size_t)height, *pu = pv + (size_t)cstride * (size_t)((height + 1) / 2);
    i32 lt[256], rt[256], gut[256], gvt[256], bt[256], i, x, y;
    u8 clip[1024];
    const int r_at = bgra ? 2 : 0, b_at = bgra ? 0 : 2;
    for (i = 0; i < 256; i++) {
        lt[i] = 298 * (i - 16) + 128 + (384 << 8);
        rt[i] = 409 * (i - 128);
        gut[i] = 100 * (i - 128);
        gvt[i] = 208 * (i - 128);
        bt[i] = 516 * (i - 128);
    }
    for (i = 0; i < 1024; i++) clip[i] = (u8)(i < 384 ? 0 : i > 384 + 255 ? 255 : i - 384);
    for (y = 0; y < height; y++) {
        const u8 *yr = py + (size_t)y * (size_t)stride, *ur = pu + (size_t)(y / 2) * (size_t)cstride, *vr = pv + (size_t)(y / 2) * (size_t)cstride;
        u8 *d = dst + (size_t)y * (size_t)dst_stride;
        for (x = 0; x < width; x++, d += 4) {
            const i32 l = lt[yr[x]], u = ur[x / 2], v = vr[x / 2];
            d[r_at] = clip[(l + rt[v]) >> 8];
            d[1] = clip[(l - gut[u] - gvt[v]) >> 8];
            d[b_at] = clip[(l + bt[u]) >> 8];
            d[3] = 255;
        }
    }
}

/* A Bitmap of the framework's, ARGB_8888; NULL when none could be made. */
static mg_jobj *new_bitmap(int width, int height)
{
    mg_jvalue config, args[3], ret;
    config.j = 0;
    if (!mg_dvm_get_static("android/graphics/Bitmap$Config", "ARGB_8888", &config) || !config.l) {
        mg_dvm_clear_pending();
        return NULL;
    }
    memset(args, 0, sizeof(args));
    args[0].i = width;
    args[1].i = height;
    args[2].l = config.l;
    ret.j = 0;
    if (!mg_dvm_call_static("android/graphics/Bitmap", "createBitmap", "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;", args, &ret)) {
        mg_dvm_clear_pending();
        return NULL;
    }
    return ret.l;
}

/* The core's bitmap of a Bitmap of this width and height in the slot, the slot given a new one when it has none of that size. */
static i64 post_bitmap(mg_jobj **slot, int width, int height, mg_java_gfx_bitmap *out)
{
    int round;
    for (round = 0; round < 2; round++) {
        mg_jvalue v;
        v.j = 0;
        if (*slot && !mg_dvm_get_field(*slot, "mNative", &v)) mg_dvm_clear_pending();
        if (v.j && mg_java_gfx_bitmap_info(v.j, out) && out->width == width && out->height == height) return v.j;
        if (!round) *slot = new_bitmap(width, height);
    }
    return 0;
}

/* A texture's buffer, as R, G, B, A (opaque but for an RGBA_8888 one), handed to the texture. */
static void post_texture(view_window *w)
{
    size_t n = (size_t)w->bw * (size_t)w->bh, i;
    const u8 *rgba = w->pixels;
    if (w->bformat != FORMAT_RGBA_8888) {
        if (w->rgba_size < n * 4) {
            free(w->rgba);
            w->rgba = (u8 *)mg_alloc(n * 4);
            w->rgba_size = n * 4;
        }
        if (w->bformat == FORMAT_YV12) {
            yv12_to_rgba(w->pixels, w->bw, w->bh, w->bstride, w->rgba, w->bw * 4, false);
            n = 0;
        }
        for (i = 0; i < n; i++) {
            u8 *d = w->rgba + i * 4;
            if (w->bformat == FORMAT_RGB_565) {
                u32 v = ((const u16 *)(const void *)w->pixels)[i], r = (v >> 11) & 31, g = (v >> 5) & 63, bl = v & 31;
                d[0] = (u8)((r << 3) | (r >> 2));
                d[1] = (u8)((g << 2) | (g >> 4));
                d[2] = (u8)((bl << 3) | (bl >> 2));
            } else {
                memcpy(d, w->pixels + i * 4, 3);
            }
            d[3] = 255;
        }
        rgba = w->rgba;
    }
    if (post_rgba(w->texture, rgba, w->bw, w->bh, false, (i64)mg_time_monotonic_ns(), &w->failed_said)) w->posts++;
}

/*
 * Every 5 s while native code draws a texture's window in software, what became of it: the frames posted, their size and
 * the range of their alpha (a decoder's RGBA with alpha 0 is a picture an opaque TextureView still shows), and whether a
 * view shows the texture. TikTok Lite's first video after its start, which its own decoder draws so, stayed black.
 */
static void texture_said(view_window *w)
{
    const u64 now = mg_time_monotonic_ns();
    mg_jvalue view;
    int lo = 255, hi = 0;
    size_t i, n;
    if (w->said_at && now - w->said_at < 5000000000ull) return;
    w->said_at = now;
    n = (size_t)w->bw * (size_t)w->bh;
    if (w->bformat == FORMAT_RGBA_8888 && w->pixels)
        for (i = 0; i < n; i += 61) {
            const int a = w->pixels[i * 4 + 3];
            if (a < lo) lo = a;
            if (a > hi) hi = a;
        }
    view.j = 0;
    if (!mg_dvm_get_field(w->texture, "meglerView", &view)) mg_dvm_clear_pending();
    if (w->bformat == FORMAT_RGBA_8888)
        mg_info("java: a SurfaceTexture drawn in software: %u frames of %dx%d posted, their alpha %d to %d, shown by %s", (unsigned)w->posts, (int)w->bw,
                (int)w->bh, lo, hi, view.l ? mg_dvm_class_name(view.l) : "no view");
    else
        mg_info("java: a SurfaceTexture drawn in software: %u frames of %dx%d posted (format 0x%x), shown by %s", (unsigned)w->posts, (int)w->bw,
                (int)w->bh, (unsigned)w->bformat, view.l ? mg_dvm_class_name(view.l) : "no view");
    w->posts = 0;
}

/* The buffer, as a whole frame of the view's: into the next Bitmap, B, G, R, A and opaque, which the view is handed. */
static void post(view_window *w)
{
    mg_java_gfx_bitmap b;
    mg_jvalue args[1], ret;
    i64 bm = post_bitmap(&w->bitmaps[w->next], w->bw, w->bh, &b);
    i32 x, y;
    if (!bm) {
        mg_note_once("java: no Bitmap for a window's software buffer: its frames are not shown");
        return;
    }
    if (w->bformat == FORMAT_YV12) yv12_to_rgba(w->pixels, w->bw, w->bh, w->bstride, (u8 *)b.pixels, b.stride, true);
    for (y = 0; w->bformat != FORMAT_YV12 && y < w->bh; y++) {
        u8 *d = (u8 *)b.pixels + (size_t)y * (size_t)b.stride;
        if (w->bformat == FORMAT_RGB_565) {
            const u16 *s = (const u16 *)(const void *)(w->pixels + (size_t)y * (size_t)w->bw * 2);
            for (x = 0; x < w->bw; x++, d += 4) {
                u32 v = s[x], r = (v >> 11) & 31, g = (v >> 5) & 63, bl = v & 31;
                d[0] = (u8)((bl << 3) | (bl >> 2));
                d[1] = (u8)((g << 2) | (g >> 4));
                d[2] = (u8)((r << 3) | (r >> 2));
                d[3] = 255;
            }
        } else {
            const u8 *s = w->pixels + (size_t)y * (size_t)w->bw * 4;
            for (x = 0; x < w->bw; x++, d += 4, s += 4) {
                d[0] = s[2];
                d[1] = s[1];
                d[2] = s[0];
                d[3] = 255;
            }
        }
    }
    mg_java_gfx_bitmap_changed(bm);
    memset(args, 0, sizeof(args));
    args[0].l = w->bitmaps[w->next];
    ret.j = 0;
    if (!mg_dvm_call_virtual(w->view, "meglerPostBitmap", "(Landroid/graphics/Bitmap;)Z", args, &ret)) mg_dvm_clear_pending();
    /* The view has this one as its front buffer now: the next post goes into the other. */
    else if (ret.z) w->next ^= 1;
}

static int vw_unlock(mg_nwindow *b)
{
    view_window *w = (view_window *)b;
    if (!w->locked) return NW_BAD_VALUE;
    if (vw_valid(b)) {
        u64 wait;
        if (w->texture) {
            post_texture(w);
            texture_said(w);
        } else {
            post(w);
        }
        /* No sooner than a sixtieth of a second after the post before was due, as a queued buffer is taken on Android. */
        wait = mg_java_gl_pace(&w->due, mg_time_monotonic_ns());
        if (wait) mg_sleep_ns(wait);
    }
    mg_atomic_xchg(&w->locked, 0);
    return vw_valid(b) ? 0 : NW_GONE;
}

static void vw_gone(mg_nwindow *b)
{
    view_window *w = (view_window *)b;
    mg_lock_acquire(&g_windows_lock);
    free(w->pixels);
    free(w->rgba);
    /* (The slot is free with its view gone; the collector's roots in it now point at nothing.) */
    memset(w, 0, sizeof(*w));
    mg_lock_release(&g_windows_lock);
}

static const mg_nwindow_ops k_view_window = { vw_size, vw_valid, vw_lock, vw_unlock, vw_egl_create, vw_egl_handle, vw_egl_swap, vw_egl_destroy, vw_gone };

/*
 * The window of a SurfaceView's surface now, or of a SurfaceTexture (one of the two is given), a reference of the caller's; NULL
 * while the view has no surface or the texture is released (Android's Surface is not valid then).
 */
static mg_nwindow *window_of(mg_jobj *view, mg_jobj *texture)
{
    view_window *w = NULL, *free_slot = NULL;
    mg_jobj *owner = view ? view : texture;
    mg_jvalue *slots;
    i32 format;
    int i;
    if (view ? !surface_view_fields() : !surface_texture_fields()) return NULL;
    slots = mg_dvm_slots(owner);
    if (view ? !slots[SV.created].z : slots[ST.released].z) {
        mg_info("java: ANativeWindow_fromSurface: %s %s: NULL", mg_dvm_class_name(owner), view ? "has no surface now" : "is released");
        return NULL;
    }
    mg_lock_acquire(&g_windows_lock);
    if (!g_windows_rooted) {
        for (i = 0; i < MAX_WINDOWS; i++) {
            mg_dvm_add_root(&g_windows[i].view);
            mg_dvm_add_root(&g_windows[i].texture);
            mg_dvm_add_root(&g_windows[i].bitmaps[0]);
            mg_dvm_add_root(&g_windows[i].bitmaps[1]);
        }
        g_windows_rooted = true;
    }
    for (i = 0; i < MAX_WINDOWS && !w; i++) {
        if (owner_of(&g_windows[i]) == owner && g_windows[i].valid) w = &g_windows[i];
        else if (!owner_of(&g_windows[i]) && !free_slot) free_slot = &g_windows[i];
    }
    if (w) {
        mg_nwindow_acquire(&w->base);
        mg_lock_release(&g_windows_lock);
        return &w->base;
    }
    if (!free_slot) {
        mg_lock_release(&g_windows_lock);
        mg_warn("java: ANativeWindow_fromSurface: native code holds %d windows already: NULL", MAX_WINDOWS);
        return NULL;
    }
    w = free_slot;
    memset(w, 0, sizeof(*w));
    w->base.refs = 1;
    w->base.ops = &k_view_window;
    if (view) {
        /* PixelFormat: OPAQUE (-1) is RGBX_8888 as Android's compositor makes it, TRANSLUCENT and TRANSPARENT RGBA_8888, the rest themselves. */
        format = slots[SV.format].i;
        w->base.format = format > 0 ? format : format == -1 ? FORMAT_RGBX_8888 : FORMAT_RGBA_8888;
        w->base.width = slots[SV.width].i;
        w->base.height = slots[SV.height].i;
    } else {
        w->base.format = FORMAT_RGBA_8888;
        w->base.width = slots[ST.width].i > 0 ? slots[ST.width].i : 1;
        w->base.height = slots[ST.height].i > 0 ? slots[ST.height].i : 1;
    }
    w->view = view;
    w->texture = texture;
    w->valid = 1;
    mg_lock_release(&g_windows_lock);
    mg_info("java: ANativeWindow_fromSurface: a window of %s%s, %dx%d, format %d", mg_dvm_class_name(owner), view ? "'s surface" : "", w->base.width,
            w->base.height, w->base.format);
    return &w->base;
}

void mg_java_ndk_view_gone(mg_jobj *view)
{
    int i, gone = 0;
    mg_lock_acquire(&g_windows_lock);
    for (i = 0; i < MAX_WINDOWS; i++) {
        if (g_windows[i].view != view || !g_windows[i].valid) continue;
        mg_atomic_xchg(&g_windows[i].valid, 0);
        gone++;
    }
    mg_lock_release(&g_windows_lock);
    if (gone) mg_info("java: the surface of %s has gone: native code's window of it is no longer valid", mg_dvm_class_name(view));
}

static mg_nwindow *g_window_from_surface(void *env, mg_jobj *surface)
{
    mg_jvalue v;
    (void)env;
    if (!surface) return NULL;
    if (!surface->dvm) {
        /* A Surface a driver made carries its window (drivers/mg_unity.c); the caller owns a reference, as on Android. */
        mg_nwindow *w = (mg_nwindow *)surface->native;
        if (w) mg_nwindow_acquire(w);
        return w;
    }
    v.j = 0;
    if (!mg_dvm_get_field(surface, "meglerView", &v)) mg_dvm_clear_pending();
    if (v.l) return window_of(v.l, NULL);
    v.j = 0;
    if (!mg_dvm_get_field(surface, "meglerTexture", &v)) mg_dvm_clear_pending();
    if (v.l) return window_of(NULL, v.l);
    mg_note_once("java: ANativeWindow_fromSurface on a Surface of neither a SurfaceView nor a SurfaceTexture: no window of it here, NULL");
    return NULL;
}

/* An ASurfaceTexture reference holds the producer window, which in turn
 * keeps the Java texture alive. Releasing it does not release the texture. */
static mg_nwindow *g_surface_texture_from_java(void *env, mg_jobj *texture)
{
    (void)env;
    if (!texture || !texture->dvm || !mg_dvm_instance_of(texture, "android/graphics/SurfaceTexture")) return NULL;
    return window_of(NULL, texture);
}

static void g_surface_texture_release(mg_nwindow *texture) { mg_nwindow_release(texture); }

static mg_nwindow *g_surface_texture_window(mg_nwindow *texture)
{
    if (!mg_nwindow_valid(texture)) return NULL;
    mg_nwindow_acquire(texture);
    return texture;
}

typedef struct texture_consumer {
    u8 *pixels;
    int width, height;
} texture_consumer;

/* These methods run under SurfaceTexture.mLock, shared with every producer. */
static bool texture_field(mg_jobj *texture, const char *name, mg_jvalue *value)
{
    memset(value, 0, sizeof(*value));
    return mg_dvm_get_field(texture, name, value);
}

static bool texture_set_long(mg_jobj *texture, const char *name, i64 n)
{
    mg_jvalue value;
    memset(&value, 0, sizeof(value));
    value.j = n;
    return mg_dvm_set_field(texture, name, value);
}

static bool texture_context(mg_jobj *texture, void **display, void **context)
{
    mg_jvalue d, c;
    if (!mg_egl_surface_current(display, context) ||
        !texture_field(texture, "mConsumerDisplay", &d) || !texture_field(texture, "mConsumerContext", &c)) return false;
    return (!d.j && !c.j) || ((void *)(mg_addr)d.j == *display && (void *)(mg_addr)c.j == *context);
}

static bool texture_save_context(mg_jobj *texture, void *display, void *context)
{
    return texture_set_long(texture, "mConsumerDisplay", (i64)(mg_addr)display) &&
           texture_set_long(texture, "mConsumerContext", (i64)(mg_addr)context);
}

static void texture_update_native(mg_jcall *call)
{
    mg_jobj *texture = call->self;
    mg_jvalue tex, front, timestamp, state, newest, yes;
    mg_java_gfx_bitmap bitmap;
    texture_consumer *consumer;
    void *display, *context;
    u8 *pixels;
    size_t size, x, y;
    i64 bm;
    call->ret.i = NW_INVALID_OPERATION;
    if (!texture_context(texture, &display, &context) || !texture_field(texture, "mTex", &tex) ||
        !texture_field(texture, "mFront", &front) || !texture_field(texture, "mTimestamp", &timestamp) ||
        !texture_field(texture, "mConsumer", &state)) return;
    memset(&newest, 0, sizeof(newest));
    if (!mg_dvm_call_virtual(texture, "meglerGpuNewest", "()Z", NULL, &newest)) return;
    if (newest.z) {
        mg_note_once("java: a GPU-only SurfaceTexture frame cannot be latched into an external GL texture");
        return;
    }
    if (!front.l) {
        if (mg_egl_surface_bind((u32)tex.i, false) && texture_save_context(texture, display, context)) call->ret.i = 0;
        return;
    }
    bm = bitmap_of(front.l);
    if (!bm || !mg_java_gfx_bitmap_info(bm, &bitmap) || bitmap.width <= 0 || bitmap.height <= 0 ||
        (size_t)bitmap.width > SIZE_MAX / 4 / (size_t)bitmap.height || bitmap.stride < 0 ||
        (size_t)bitmap.stride < (size_t)bitmap.width * 4) return;
    size = (size_t)bitmap.width * (size_t)bitmap.height * 4;
    pixels = (u8 *)mg_alloc(size);
    for (y = 0; y < (size_t)bitmap.height; y++) {
        const u8 *src = (const u8 *)bitmap.pixels + y * (size_t)bitmap.stride;
        u8 *dst = pixels + y * (size_t)bitmap.width * 4;
        for (x = 0; x < (size_t)bitmap.width; x++, src += 4, dst += 4) {
            dst[0] = src[2]; dst[1] = src[1]; dst[2] = src[0]; dst[3] = src[3];
        }
    }
    if (!mg_egl_surface_upload((u32)tex.i, pixels, bitmap.width, bitmap.height)) {
        free(pixels);
        mg_warn("java: failed to upload a SurfaceTexture frame to the current GL context");
        return;
    }
    consumer = (texture_consumer *)(mg_addr)state.j;
    if (!consumer) {
        consumer = (texture_consumer *)mg_alloc(sizeof(*consumer));
        memset(consumer, 0, sizeof(*consumer));
        if (!texture_set_long(texture, "mConsumer", (i64)(mg_addr)consumer)) {
            free(consumer);
            free(pixels);
            return;
        }
    }
    free(consumer->pixels);
    consumer->pixels = pixels;
    consumer->width = bitmap.width;
    consumer->height = bitmap.height;
    memset(&yes, 0, sizeof(yes));
    yes.z = 1;
    if (!texture_save_context(texture, display, context) || !texture_set_long(texture, "mLatchedTimestamp", timestamp.j) ||
        !mg_dvm_set_field(texture, "mHasLatched", yes)) return;
    call->ret.i = 0;
}

static void texture_attach_native(mg_jcall *call)
{
    mg_jvalue state;
    texture_consumer *consumer;
    void *display, *context;
    u32 texture = (u32)call->args[0].i;
    call->ret.i = NW_INVALID_OPERATION;
    if (!mg_egl_surface_current(&display, &context) || !texture_field(call->self, "mConsumer", &state) ||
        !mg_egl_surface_bind(texture, true)) return;
    consumer = (texture_consumer *)(mg_addr)state.j;
    if ((consumer && consumer->pixels && !mg_egl_surface_upload(texture, consumer->pixels, consumer->width, consumer->height)) ||
        !texture_save_context(call->self, display, context)) {
        mg_egl_surface_delete(texture);
        return;
    }
    call->ret.i = 0;
}

static void texture_detach_native(mg_jcall *call)
{
    mg_jvalue tex;
    void *display, *context;
    call->ret.i = NW_INVALID_OPERATION;
    if (!texture_context(call->self, &display, &context) || !texture_field(call->self, "mTex", &tex) ||
        !mg_egl_surface_delete((u32)tex.i) || !texture_save_context(call->self, NULL, NULL)) return;
    call->ret.i = 0;
}

static void texture_free_native(mg_jcall *call)
{
    mg_jvalue state;
    texture_consumer *consumer;
    if (!texture_field(call->self, "mConsumer", &state)) return;
    consumer = (texture_consumer *)(mg_addr)state.j;
    if (!texture_set_long(call->self, "mConsumer", 0)) return;
    if (consumer) {
        free(consumer->pixels);
        free(consumer);
    }
}

static void input_queue_unhandled_key(void *ctx, int keycode, bool down)
{
    java_input_queue *state = (java_input_queue *)ctx;
    mg_jvalue args[2];
    mg_lock_acquire(&g_java_input_queue_lock);
    if (state->owner) {
        memset(args, 0, sizeof(args));
        args[0].i = keycode;
        args[1].z = down;
        if (!mg_dvm_call_virtual(state->owner, "meglerUnhandledKey", "(IZ)V", args, NULL))
            mg_dvm_clear_pending();
    }
    mg_lock_release(&g_java_input_queue_lock);
}

static void InputQueue_nativeInit(mg_jcall *call)
{
    java_input_queue *state = NULL;
    int i;
    call->ret.j = 0;
    mg_lock_acquire(&g_java_input_queue_lock);
    if (!g_java_input_queue_roots) {
        for (i = 0; i < MAX_JAVA_INPUT_QUEUES; i++) mg_dvm_add_root(&g_java_input_queues[i].owner);
        g_java_input_queue_roots = true;
    }
    for (i = 0; i < MAX_JAVA_INPUT_QUEUES && !state; i++)
        if (!g_java_input_queues[i].queue) state = &g_java_input_queues[i];
    if (state) {
        state->queue = mg_input_queue_create();
        state->owner = state->queue ? call->args[0].l : NULL;
        if (state->queue) mg_input_queue_on_unhandled_key(state->queue, input_queue_unhandled_key, state);
    }
    mg_lock_release(&g_java_input_queue_lock);
    if (!state || !state->queue) {
        mg_warn("java: no native InputQueue slot is available; native window input cannot be taken");
        return;
    }
    call->ret.j = (i64)(intptr_t)state->queue;
}

static void InputQueue_nativeDispose(mg_jcall *call)
{
    mg_input_queue *queue = (mg_input_queue *)(intptr_t)call->args[0].j;
    int i;
    if (!queue) return;
    mg_lock_acquire(&g_java_input_queue_lock);
    for (i = 0; i < MAX_JAVA_INPUT_QUEUES; i++) {
        if (g_java_input_queues[i].queue == queue) {
            g_java_input_queues[i].queue = NULL;
            g_java_input_queues[i].owner = NULL;
            break;
        }
    }
    mg_lock_release(&g_java_input_queue_lock);
    if (i < MAX_JAVA_INPUT_QUEUES) mg_input_queue_destroy(queue);
}

static void InputQueue_nativeEvent(mg_jcall *call)
{
    mg_input_queue *queue = (mg_input_queue *)(intptr_t)call->args[0].j;
    mg_jobj *values = call->args[1].l, *axes = call->args[2].l;
    mg_input_desc event;
    const i32 *v;
    const float *f;
    int i, pointer_count;
    if (!queue || !values || values->kind != MG_J_PRIM_ARRAY || values->u.arr.etype != 'I' ||
        values->u.arr.len < 14) return;
    v = (const i32 *)values->u.arr.data;
    memset(&event, 0, sizeof(event));
    event.key = v[0] != 0;
    event.action = v[1];
    event.source = v[2];
    event.device = v[3];
    event.meta = v[4];
    event.flags = v[5];
    event.keycode = v[6];
    event.scancode = v[7];
    event.repeat = v[8];
    event.button_state = v[9];
    event.action_button = v[10];
    event.edge_flags = v[11];
    pointer_count = event.key ? 0 : v[12];
    if (pointer_count < 0 || pointer_count > MG_INPUT_POINTERS ||
        values->u.arr.len < 14u + 2u * (u32)pointer_count) return;
    if (pointer_count && (!axes || axes->kind != MG_J_PRIM_ARRAY || axes->u.arr.etype != 'F' ||
                          axes->u.arr.len < (u32)pointer_count * MG_INPUT_AXES)) return;
    event.pointer_count = pointer_count;
    event.down_ago_ns = (i64)v[13] * 1000000;
    f = axes ? (const float *)axes->u.arr.data : NULL;
    for (i = 0; i < pointer_count; i++) {
        event.ids[i] = v[14 + i];
        event.tools[i] = v[14 + pointer_count + i];
        memcpy(event.axes[i], f + i * MG_INPUT_AXES, sizeof(event.axes[i]));
    }
    mg_input_queue_event(queue, &event);
    mg_note_once("ACL input: forwarded a Java-window event to its native queue");
}

static const mg_jhle k_input_queue_natives[] = {
    { "android/view/InputQueue", "nativeInit", "(Landroid/view/InputQueue;)J", InputQueue_nativeInit },
    { "android/view/InputQueue", "nativeDispose", "(J)V", InputQueue_nativeDispose },
    { "android/view/InputQueue", "nativeEvent", "(J[I[F)V", InputQueue_nativeEvent },
    { NULL, NULL, NULL, NULL }
};

const mg_jhle *mg_java_input_queue_natives(void) { return k_input_queue_natives; }

static const mg_jhle k_surface_texture_natives[] = {
    { "android/graphics/SurfaceTexture", "meglerUpdateTexImage", "()I", texture_update_native },
    { "android/graphics/SurfaceTexture", "meglerAttachToGLContext", "(I)I", texture_attach_native },
    { "android/graphics/SurfaceTexture", "meglerDetachFromGLContext", "()I", texture_detach_native },
    { "android/graphics/SurfaceTexture", "meglerFreeConsumer", "()V", texture_free_native },
    { NULL, NULL, NULL, NULL }
};

const mg_jhle *mg_java_surface_texture_natives(void) { return k_surface_texture_natives; }

static int texture_invoke(mg_nwindow *handle, const char *name, const char *sig, mg_jvalue *args, mg_jvalue *ret)
{
    view_window *window = (view_window *)handle;
    mg_dvm_class *cls;
    if (!mg_nwindow_valid(handle) || !window->texture) return NW_INVALID_OPERATION;
    cls = mg_dvm_find_class("android/graphics/SurfaceTexture");
    if (!cls || !mg_dvm_find_method(cls, "meglerUpdateTexImage", "()I", false)) {
        mg_warn("java: ASurfaceTexture GL consumer requires the updated framework DEX");
        mg_dvm_clear_pending();
        return NW_INVALID_OPERATION;
    }
    if (!mg_dvm_call_virtual(window->texture, name, sig, args, ret)) {
        char why[300];
        mg_warn("java: ASurfaceTexture.%s failed: %s", name, mg_dvm_describe_pending(why, sizeof(why)));
        mg_dvm_clear_pending();
        return NW_INVALID_OPERATION;
    }
    return 0;
}

static int g_surface_texture_attach(mg_nwindow *texture, u32 name)
{
    mg_jvalue arg;
    memset(&arg, 0, sizeof(arg));
    arg.i = (i32)name;
    return texture_invoke(texture, "attachToGLContext", "(I)V", &arg, NULL);
}

static int g_surface_texture_detach(mg_nwindow *texture)
{
    return texture_invoke(texture, "detachFromGLContext", "()V", NULL, NULL);
}

static int g_surface_texture_update(mg_nwindow *texture)
{
    return texture_invoke(texture, "updateTexImage", "()V", NULL, NULL);
}

static i64 g_surface_texture_timestamp(mg_nwindow *texture)
{
    mg_jvalue ret;
    memset(&ret, 0, sizeof(ret));
    texture_invoke(texture, "getTimestamp", "()J", NULL, &ret);
    return ret.j;
}

static void g_surface_texture_matrix(mg_nwindow *texture, float *matrix)
{
    mg_jvalue arg;
    if (!matrix) return;
    memset(&arg, 0, sizeof(arg));
    arg.l = mg_dvm_new_array("[F", 16);
    if (arg.l && !texture_invoke(texture, "getTransformMatrix", "([F)V", &arg, NULL))
        memcpy(matrix, arg.l->u.arr.data, 16 * sizeof(*matrix));
}

/* --------------------------------------------- the asset manager of an AssetManager
 *
 * AAssetManager_fromJava. The framework's AssetManager is one of three kinds (android/content/res/AssetManager.java): the
 * app's own, whose native manager is the app's (ndk/mg_ndk.c: the assets of the app's APKs), as is a driver's stand-in for
 * one and the platform's; and another package's (meglerForPackage: Google Play services' or microG's inside an app that
 * hosts them, what createPackageContext gives), whose native manager reads that package's APK and then its splits, the ones
 * its open() reads from Java (meglerPackageApk, meglerPackageSplits: the core's numbers of them). Android's is the native
 * half of the very object, so native code reads what Java reads.
 *
 * It was the app's manager for every AssetManager. The map of microG's Google Maps is MapLibre's, whose native library is
 * given the AssetManager of microG's context and opens the style's sprites and glyphs with it ("asset://sprites.json",
 * "asset://Roboto%20Medium/0-255.pbf", files of microG's APK): they were looked for in the app's APKs, and Citymapper's log
 * (0.1.0.690) had "Failed to load sprite: Could not read asset" and "Failed to load glyph range 0-255 for font stack Roboto
 * Medium: Could not read asset" for every font of the style -- the pictures and the letters the map's style draws with.
 */
#define MAX_PACKAGE_APKS 40

static void *g_am_from_java(void *env, mg_jobj *am)
{
    const mg_zip *apks[MAX_PACKAGE_APKS];
    mg_jvalue v;
    void *mgr;
    int n = 0, base;
    u32 i;
    (void)env;
    if (!am || !am->dvm || !mg_dvm_instance_of(am, "android/content/res/AssetManager")) return mg_asset_manager();
    v.j = 0;
    if (!mg_dvm_call_virtual(am, "meglerPackageApk", "()I", NULL, &v)) {
        mg_dvm_clear_pending();
        return mg_asset_manager();
    }
    base = v.i;
    if (base <= 0) return mg_asset_manager();          /* the app's own (0); a package whose APK could not be opened has none */
    if (mg_java_apk(base)) apks[n++] = mg_java_apk(base);
    v.j = 0;
    if (!mg_dvm_call_virtual(am, "meglerPackageSplits", "()[I", NULL, &v)) mg_dvm_clear_pending();
    else if (v.l && v.l->kind == MG_J_PRIM_ARRAY) {
        const i32 *numbers = (const i32 *)v.l->u.arr.data;
        for (i = 0; i < v.l->u.arr.len && n < MAX_PACKAGE_APKS; i++)
            if (mg_java_apk(numbers[i])) apks[n++] = mg_java_apk(numbers[i]);
    }
    mgr = mg_asset_manager_of(apks, n);
    {
        static volatile i32 said;
        if (mg_atomic_add(&said, 1) <= 8)
            mg_info("java: AAssetManager_fromJava: another package's AssetManager -- native code reads the assets of its %d APK(s), the first %s", n,
                    n ? apks[0]->path : "none");
    }
    return mgr;
}

static const mg_sym k_java_ndk[] = {
    MG_WRAP("AndroidBitmap_getInfo", g_bitmap_get_info), MG_WRAP("AndroidBitmap_lockPixels", g_bitmap_lock),
    MG_WRAP("AndroidBitmap_unlockPixels", g_bitmap_unlock),
    MG_WRAP("ANativeWindow_fromSurface", g_window_from_surface),
    MG_WRAP("ASurfaceTexture_fromSurfaceTexture", g_surface_texture_from_java),
    MG_WRAP("ASurfaceTexture_release", g_surface_texture_release),
    MG_WRAP("ASurfaceTexture_acquireANativeWindow", g_surface_texture_window),
    MG_WRAP("ASurfaceTexture_attachToGLContext", g_surface_texture_attach),
    MG_WRAP("ASurfaceTexture_detachFromGLContext", g_surface_texture_detach),
    MG_WRAP("ASurfaceTexture_updateTexImage", g_surface_texture_update),
    MG_WRAP("ASurfaceTexture_getTimestamp", g_surface_texture_timestamp),
    MG_WRAP("ASurfaceTexture_getTransformMatrix", g_surface_texture_matrix),
    MG_WRAP("AAssetManager_fromJava", g_am_from_java),
    MG_END
};

const mg_sym *mg_java_ndk_table(void) { return k_java_ndk; }
